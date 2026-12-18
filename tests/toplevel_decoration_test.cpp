#include "ui/window/detached_window_host.h"
#include "render/scene/node.h"
#include "tests/test_check.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_connection.h"
#include "xdg-decoration-unstable-v1-server-protocol.h"
#include "xdg-shell-server-protocol.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <optional>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <wayland-client-core.h>
#include <wayland-server-core.h>
#include <wayland-server-protocol.h>

namespace {

  class ScopedWaylandSocketEnv {
  public:
    explicit ScopedWaylandSocketEnv(int fd) {
      if (const char* existing = std::getenv("WAYLAND_SOCKET")) {
        m_previous = existing;
      }
      const std::string value = std::to_string(fd);
      setenv("WAYLAND_SOCKET", value.c_str(), 1);
    }

    ~ScopedWaylandSocketEnv() {
      if (m_previous.has_value()) {
        setenv("WAYLAND_SOCKET", m_previous->c_str(), 1);
      } else {
        unsetenv("WAYLAND_SOCKET");
      }
    }

  private:
    std::optional<std::string> m_previous;
  };

  class MockWaylandServer {
  public:
    struct Options {
      bool advertiseDecorationManager = true;
      std::uint32_t initialConfigureMode = ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE;
      std::optional<std::uint32_t> overrideMode;
    };

    MockWaylandServer() : MockWaylandServer(Options{}) {}
    explicit MockWaylandServer(Options options) : m_options(options) {
      int sockets[2] = {-1, -1};
      TEST_CHECK(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets) == 0);
      m_clientFd = sockets[1];

      m_display = wl_display_create();
      TEST_CHECK(m_display != nullptr);
      TEST_CHECK(
          wl_global_create(m_display, &wl_compositor_interface, 4, this, &bindCompositor) != nullptr
      );
      TEST_CHECK(
          wl_global_create(m_display, &xdg_wm_base_interface, 2, this, &bindXdgWmBase) != nullptr
      );
      if (m_options.advertiseDecorationManager) {
        TEST_CHECK(
            wl_global_create(
                m_display,
                &zxdg_decoration_manager_v1_interface,
                1,
                this,
                &bindDecorationManager
            )
            != nullptr
        );
      }
      TEST_CHECK(wl_client_create(m_display, sockets[0]) != nullptr);

      m_thread = std::jthread([this](const std::stop_token& stopToken) {
        wl_event_loop* loop = wl_display_get_event_loop(m_display);
        while (!stopToken.stop_requested()) {
          wl_event_loop_dispatch(loop, 5);
          wl_display_flush_clients(m_display);
        }
      });
    }

    ~MockWaylandServer() {
      m_thread.request_stop();
      if (m_thread.joinable()) {
        m_thread.join();
      }
      if (m_display != nullptr) {
        wl_display_destroy(m_display);
      }
    }

    [[nodiscard]] int clientFd() const noexcept { return m_clientFd; }

    void setOverrideMode(std::optional<std::uint32_t> mode) {
      std::scoped_lock lock(m_mutex);
      m_options.overrideMode = mode;
    }

    [[nodiscard]] std::vector<std::string> events() const {
      std::scoped_lock lock(m_mutex);
      return m_events;
    }

    [[nodiscard]] bool waitForEvent(
        const std::string& name,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(1000)
    ) const {
      std::unique_lock lock(m_mutex);
      return m_cv.wait_for(lock, timeout, [&] {
        return std::ranges::any_of(m_events, [&](const auto& event) { return event == name; });
      });
    }

  private:
    void recordEvent(std::string name) {
      {
        std::scoped_lock lock(m_mutex);
        m_events.push_back(std::move(name));
      }
      m_cv.notify_all();
    }

    std::uint32_t resolvedModeForRequest(std::optional<std::uint32_t> requested) {
      std::scoped_lock lock(m_mutex);
      if (m_options.overrideMode.has_value()) {
        return *m_options.overrideMode;
      }
      if (requested.has_value()) {
        return *requested;
      }
      return m_options.initialConfigureMode;
    }

    void sendSurfaceConfigure(bool includeDecoration) {
      if (m_xdgSurfaceResource == nullptr || m_toplevelResource == nullptr) {
        return;
      }
      if (includeDecoration && m_decorationResource != nullptr) {
        zxdg_toplevel_decoration_v1_send_configure(
            m_decorationResource,
            resolvedModeForRequest(m_lastRequestedMode)
        );
      }
      wl_array states;
      wl_array_init(&states);
      xdg_toplevel_send_configure(m_toplevelResource, 800, 600, &states);
      wl_array_release(&states);
      xdg_surface_send_configure(m_xdgSurfaceResource, ++m_serial);
    }

    static void
    bindCompositor(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
      static constexpr struct wl_compositor_interface impl = {
          .create_surface = &compositorCreateSurface,
          .create_region = &compositorCreateRegion,
      };
      auto* res =
          wl_resource_create(client, &wl_compositor_interface, static_cast<int>(version), id);
      wl_resource_set_implementation(res, &impl, data, nullptr);
    }

    static void
    compositorCreateSurface(wl_client* client, wl_resource* resource, std::uint32_t id) {
      static constexpr struct wl_surface_interface impl = {
          .destroy = &destroyResource,
          .attach = &surfaceAttach,
          .damage = &surfaceDamage,
          .frame = &surfaceFrame,
          .set_opaque_region = &surfaceSetRegion,
          .set_input_region = &surfaceSetRegion,
          .commit = &surfaceCommit,
          .set_buffer_transform = &surfaceSetInt,
          .set_buffer_scale = &surfaceSetInt,
          .damage_buffer = &surfaceDamage,
          .offset = &surfaceOffset,
      };
      auto* res =
          wl_resource_create(client, &wl_surface_interface, wl_resource_get_version(resource), id);
      wl_resource_set_implementation(res, &impl, wl_resource_get_user_data(resource), nullptr);
    }

    static void compositorCreateRegion(wl_client* client, wl_resource* resource, std::uint32_t id) {
      static constexpr struct wl_region_interface impl = {
          .destroy = &destroyResource,
          .add = &regionModify,
          .subtract = &regionModify,
      };
      auto* res =
          wl_resource_create(client, &wl_region_interface, wl_resource_get_version(resource), id);
      wl_resource_set_implementation(res, &impl, wl_resource_get_user_data(resource), nullptr);
    }

    static void surfaceAttach(wl_client*, wl_resource*, wl_resource*, std::int32_t, std::int32_t) {}
    static void surfaceDamage(
        wl_client*,
        wl_resource*,
        std::int32_t,
        std::int32_t,
        std::int32_t,
        std::int32_t
    ) {}
    static void surfaceFrame(wl_client* client, wl_resource*, std::uint32_t callback) {
      auto* res = wl_resource_create(client, &wl_callback_interface, 1, callback);
      wl_callback_send_done(res, 0);
      wl_resource_destroy(res);
    }
    static void surfaceSetRegion(wl_client*, wl_resource*, wl_resource*) {}
    static void surfaceSetInt(wl_client*, wl_resource*, std::int32_t) {}
    static void surfaceOffset(wl_client*, wl_resource*, std::int32_t, std::int32_t) {}
    static void
    regionModify(wl_client*, wl_resource*, std::int32_t, std::int32_t, std::int32_t, std::int32_t) {
    }

    static void surfaceCommit(wl_client*, wl_resource* resource) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->recordEvent("wl_surface.commit");
      if (!self->m_initialConfigured
          && self->m_xdgSurfaceResource != nullptr
          && self->m_toplevelResource != nullptr) {
        self->m_initialConfigured = true;
        self->sendSurfaceConfigure(self->m_decorationResource != nullptr);
      }
    }

    static void
    bindXdgWmBase(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
      static constexpr struct xdg_wm_base_interface impl = {
          .destroy = &destroyResource,
          .create_positioner = &wmBaseCreatePositioner,
          .get_xdg_surface = &wmBaseGetXdgSurface,
          .pong = &wmBasePong,
      };
      auto* res = wl_resource_create(client, &xdg_wm_base_interface, static_cast<int>(version), id);
      wl_resource_set_implementation(res, &impl, data, nullptr);
    }

    static void wmBaseCreatePositioner(wl_client* client, wl_resource* resource, std::uint32_t id) {
      auto* res = wl_resource_create(
          client,
          &xdg_positioner_interface,
          wl_resource_get_version(resource),
          id
      );
      wl_resource_set_implementation(res, nullptr, nullptr, nullptr);
    }

    static void wmBasePong(wl_client*, wl_resource*, std::uint32_t) {}

    static void
    wmBaseGetXdgSurface(wl_client* client, wl_resource* resource, std::uint32_t id, wl_resource*) {
      static constexpr struct xdg_surface_interface impl = {
          .destroy = &xdgSurfaceDestroy,
          .get_toplevel = &xdgSurfaceGetToplevel,
          .get_popup = &xdgSurfaceGetPopup,
          .set_window_geometry = &xdgSurfaceSetWindowGeometry,
          .ack_configure = &xdgSurfaceAckConfigure,
      };
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      auto* res =
          wl_resource_create(client, &xdg_surface_interface, wl_resource_get_version(resource), id);
      self->m_xdgSurfaceResource = res;
      wl_resource_set_implementation(res, &impl, self, nullptr);
    }

    static void xdgSurfaceDestroy(wl_client*, wl_resource* resource) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->m_xdgSurfaceResource = nullptr;
      self->recordEvent("xdg_surface.destroy");
      wl_resource_destroy(resource);
    }

    static void xdgSurfaceGetToplevel(wl_client* client, wl_resource* resource, std::uint32_t id) {
      static constexpr struct xdg_toplevel_interface impl = {
          .destroy = &toplevelDestroy,
          .set_parent = &toplevelSetResource,
          .set_title = &toplevelSetString,
          .set_app_id = &toplevelSetString,
          .show_window_menu = &toplevelShowWindowMenu,
          .move = &toplevelMove,
          .resize = &toplevelResize,
          .set_max_size = &toplevelSetSize,
          .set_min_size = &toplevelSetSize,
          .set_maximized = &toplevelNoop,
          .unset_maximized = &toplevelNoop,
          .set_fullscreen = &toplevelSetFullscreen,
          .unset_fullscreen = &toplevelNoop,
          .set_minimized = &toplevelSetMinimized,
      };
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      auto* res = wl_resource_create(
          client,
          &xdg_toplevel_interface,
          wl_resource_get_version(resource),
          id
      );
      self->m_toplevelResource = res;
      wl_resource_set_implementation(res, &impl, self, nullptr);
    }

    static void xdgSurfaceGetPopup(
        wl_client* client,
        wl_resource* resource,
        std::uint32_t id,
        wl_resource*,
        wl_resource*
    ) {
      auto* res =
          wl_resource_create(client, &xdg_popup_interface, wl_resource_get_version(resource), id);
      wl_resource_set_implementation(res, nullptr, nullptr, nullptr);
    }

    static void xdgSurfaceSetWindowGeometry(
        wl_client*,
        wl_resource*,
        std::int32_t,
        std::int32_t,
        std::int32_t,
        std::int32_t
    ) {}
    static void xdgSurfaceAckConfigure(wl_client*, wl_resource* resource, std::uint32_t) {
      static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource))
          ->recordEvent("xdg_surface.ack_configure");
    }

    static void toplevelDestroy(wl_client*, wl_resource* resource) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->m_toplevelResource = nullptr;
      self->recordEvent("xdg_toplevel.destroy");
      wl_resource_destroy(resource);
    }

    static void toplevelSetResource(wl_client*, wl_resource*, wl_resource*) {}
    static void toplevelSetString(wl_client*, wl_resource*, const char*) {}
    static void toplevelShowWindowMenu(
        wl_client*,
        wl_resource*,
        wl_resource*,
        std::uint32_t,
        std::int32_t,
        std::int32_t
    ) {}
    static void toplevelMove(wl_client*, wl_resource*, wl_resource*, std::uint32_t) {}
    static void
    toplevelResize(wl_client*, wl_resource*, wl_resource*, std::uint32_t, std::uint32_t) {}
    static void toplevelSetSize(wl_client*, wl_resource*, std::int32_t, std::int32_t) {}
    static void toplevelNoop(wl_client*, wl_resource*) {}
    static void toplevelSetFullscreen(wl_client*, wl_resource*, wl_resource*) {}

    static void toplevelSetMinimized(wl_client*, wl_resource* resource) {
      static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource))
          ->recordEvent("xdg_toplevel.set_minimized");
    }

    static void
    bindDecorationManager(wl_client* client, void* data, std::uint32_t version, std::uint32_t id) {
      static constexpr struct zxdg_decoration_manager_v1_interface impl = {
          .destroy = &destroyResource,
          .get_toplevel_decoration = &decorationManagerGetToplevelDecoration,
      };
      auto* res = wl_resource_create(
          client,
          &zxdg_decoration_manager_v1_interface,
          static_cast<int>(version),
          id
      );
      wl_resource_set_implementation(res, &impl, data, nullptr);
    }

    static void decorationManagerGetToplevelDecoration(
        wl_client* client,
        wl_resource* resource,
        std::uint32_t id,
        wl_resource*
    ) {
      static constexpr struct zxdg_toplevel_decoration_v1_interface impl = {
          .destroy = &decorationDestroy,
          .set_mode = &decorationSetMode,
          .unset_mode = &decorationUnsetMode,
      };
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      auto* res = wl_resource_create(
          client,
          &zxdg_toplevel_decoration_v1_interface,
          wl_resource_get_version(resource),
          id
      );
      self->m_decorationResource = res;
      wl_resource_set_implementation(res, &impl, self, nullptr);
      self->recordEvent("zxdg_decoration_manager_v1.get_toplevel_decoration");
    }

    static void decorationDestroy(wl_client*, wl_resource* resource) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->m_decorationResource = nullptr;
      self->recordEvent("zxdg_toplevel_decoration_v1.destroy");
      wl_resource_destroy(resource);
    }

    static void decorationSetMode(wl_client*, wl_resource* resource, std::uint32_t mode) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->m_lastRequestedMode = mode;
      self->recordEvent(
          mode == ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE ? "decoration.set_mode(server)"
                                                               : "decoration.set_mode(client)"
      );
      if (self->m_initialConfigured) {
        self->sendSurfaceConfigure(true);
      }
    }

    static void decorationUnsetMode(wl_client*, wl_resource* resource) {
      auto* self = static_cast<MockWaylandServer*>(wl_resource_get_user_data(resource));
      self->m_lastRequestedMode.reset();
      self->recordEvent("decoration.unset_mode");
      if (self->m_initialConfigured) {
        self->sendSurfaceConfigure(true);
      }
    }

    static void destroyResource(wl_client*, wl_resource* resource) {
      wl_resource_destroy(resource);
    }

    Options m_options;
    int m_clientFd = -1;
    wl_display* m_display = nullptr;
    std::jthread m_thread;
    wl_resource* m_xdgSurfaceResource = nullptr;
    wl_resource* m_toplevelResource = nullptr;
    wl_resource* m_decorationResource = nullptr;
    std::optional<std::uint32_t> m_lastRequestedMode;
    bool m_initialConfigured = false;
    std::uint32_t m_serial = 1;
    mutable std::mutex m_mutex;
    mutable std::condition_variable m_cv;
    std::vector<std::string> m_events;
  };

  void testOptInDisabledPreservesExistingBehaviour() {
    MockWaylandServer server;
    ScopedWaylandSocketEnv env(server.clientFd());
    WaylandConnection connection;
    TEST_CHECK(connection.connect());
    TEST_CHECK(connection.hasXdgDecorationManager());

    ToplevelSurface surface(connection);
    TEST_CHECK(
        surface.initialize(nullptr, {.title = "Test", .enableDecorationNegotiation = false})
    );
    TEST_CHECK(surface.decorationMode() == ToplevelDecorationMode::Unknown);
    for (const auto& event : server.events()) {
      TEST_CHECK(event != "zxdg_decoration_manager_v1.get_toplevel_decoration");
    }
  }

  void testServerSideNegotiationAndTeardownOrder() {
    MockWaylandServer server;
    ScopedWaylandSocketEnv env(server.clientFd());
    WaylandConnection connection;
    TEST_CHECK(connection.connect());

    std::vector<ToplevelDecorationMode> observedModes;
    {
      ToplevelSurface surface(connection);
      surface.setDecorationModeCallback([&](ToplevelDecorationMode mode) {
        observedModes.push_back(mode);
      });
      TEST_CHECK(surface.initialize(
          nullptr,
          {
              .title = "Test",
              .enableDecorationNegotiation = true,
              .decorationPreference = ToplevelDecorationPreference::ServerSide,
          }
      ));
      TEST_CHECK(surface.decorationMode() == ToplevelDecorationMode::ServerSide);
      TEST_CHECK(observedModes.size() == 1);
      TEST_CHECK(observedModes[0] == ToplevelDecorationMode::ServerSide);

      // Repeated identical preference should be deduplicated.
      surface.setDecorationPreference(ToplevelDecorationPreference::ServerSide);
      surface.setMinimized();
      wl_display_roundtrip(connection.display());
      TEST_CHECK(server.waitForEvent("xdg_toplevel.set_minimized"));
    }

    wl_display_roundtrip(connection.display());
    TEST_CHECK(server.waitForEvent("xdg_toplevel.destroy"));
    const auto events = server.events();
    std::optional<std::size_t> getDecoIdx;
    std::optional<std::size_t> setModeIdx;
    std::optional<std::size_t> commitIdx;
    std::optional<std::size_t> destroyDecoIdx;
    std::optional<std::size_t> destroyToplevelIdx;
    int setServerCount = 0;
    for (std::size_t i = 0; i < events.size(); ++i) {
      if (events[i] == "zxdg_decoration_manager_v1.get_toplevel_decoration" && !getDecoIdx)
        getDecoIdx = i;
      if (events[i] == "decoration.set_mode(server)") {
        ++setServerCount;
        if (!setModeIdx)
          setModeIdx = i;
      }
      if (events[i] == "wl_surface.commit" && !commitIdx)
        commitIdx = i;
      if (events[i] == "zxdg_toplevel_decoration_v1.destroy" && !destroyDecoIdx)
        destroyDecoIdx = i;
      if (events[i] == "xdg_toplevel.destroy" && !destroyToplevelIdx)
        destroyToplevelIdx = i;
    }
    TEST_CHECK(getDecoIdx.has_value() && setModeIdx.has_value() && commitIdx.has_value());
    TEST_CHECK(*getDecoIdx < *setModeIdx && *setModeIdx < *commitIdx);
    TEST_CHECK(setServerCount == 1);
    TEST_CHECK(destroyDecoIdx.has_value() && destroyToplevelIdx.has_value());
    TEST_CHECK(*destroyDecoIdx < *destroyToplevelIdx);
  }

  void testCompositorOverrideAndRuntimeSwitch() {
    MockWaylandServer server({
        .advertiseDecorationManager = true,
        .initialConfigureMode = ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE,
        .overrideMode = ZXDG_TOPLEVEL_DECORATION_V1_MODE_SERVER_SIDE,
    });
    ScopedWaylandSocketEnv env(server.clientFd());
    WaylandConnection connection;
    TEST_CHECK(connection.connect());

    std::vector<ToplevelDecorationMode> observedModes;
    ToplevelSurface surface(connection);
    surface.setDecorationModeCallback([&](ToplevelDecorationMode mode) {
      observedModes.push_back(mode);
    });
    TEST_CHECK(surface.initialize(
        nullptr,
        {
            .title = "Test",
            .enableDecorationNegotiation = true,
            .decorationPreference = ToplevelDecorationPreference::ClientSide,
        }
    ));
    // Compositor enforced ServerSide even though client requested ClientSide.
    TEST_CHECK(surface.decorationMode() == ToplevelDecorationMode::ServerSide);

    server.setOverrideMode(std::nullopt);
    surface.setDecorationPreference(ToplevelDecorationPreference::Unset);
    wl_display_roundtrip(connection.display());
    TEST_CHECK(server.waitForEvent("decoration.unset_mode"));

    surface.setDecorationPreference(ToplevelDecorationPreference::ClientSide);
    wl_display_roundtrip(connection.display());
    TEST_CHECK(surface.decorationMode() == ToplevelDecorationMode::ClientSide);
    TEST_CHECK(observedModes.size() == 2);
    TEST_CHECK(observedModes[1] == ToplevelDecorationMode::ClientSide);
  }

  void testMissingDecorationManagerGracefulFallback() {
    MockWaylandServer server({.advertiseDecorationManager = false});
    ScopedWaylandSocketEnv env(server.clientFd());
    WaylandConnection connection;
    TEST_CHECK(connection.connect());
    TEST_CHECK(!connection.hasXdgDecorationManager());

    ToplevelSurface surface(connection);
    TEST_CHECK(surface.initialize(
        nullptr,
        {
            .title = "Test",
            .enableDecorationNegotiation = true,
            .decorationPreference = ToplevelDecorationPreference::ServerSide,
        }
    ));
    TEST_CHECK(surface.decorationMode() == ToplevelDecorationMode::Unknown);
    surface.setDecorationPreference(ToplevelDecorationPreference::ClientSide);
  }

  void testConcurrentDetachedHosts() {
    MockWaylandServer server;
    ScopedWaylandSocketEnv env(server.clientFd());
    WaylandConnection connection;
    TEST_CHECK(connection.connect());
    RenderContext renderer;
    AnimationManager clock;
    ToplevelSurface parent(connection);
    TEST_CHECK(parent.initialize(nullptr, {.title = "Parent"}));
    Node firstRoot, secondRoot;
    ui::DetachedWindowHost second(connection, renderer, clock);
    second.setRenderContext(nullptr); // Mock compositor supplies protocol objects without EGL.
    TEST_CHECK(second.open(&parent, {.title = "Second"}, 800, 600));
    second.setSceneRoot(&secondRoot);
    {
      ui::DetachedWindowHost first(connection, renderer, clock);
      first.setRenderContext(nullptr);
      TEST_CHECK(first.open(&parent, {.title = "First"}, 800, 600));
      first.setSceneRoot(&firstRoot);
      TEST_CHECK(firstRoot.animationManager() == &clock);
      TEST_CHECK(secondRoot.animationManager() == &clock);
      TEST_CHECK(first.wlSurface() != second.wlSurface());
    }
    TEST_CHECK(firstRoot.animationManager() == nullptr);
    TEST_CHECK(secondRoot.animationManager() == &clock);
    TEST_CHECK(second.isRunning());
  }

} // namespace

int main() {
  testOptInDisabledPreservesExistingBehaviour();
  testServerSideNegotiationAndTeardownOrder();
  testCompositorOverrideAndRuntimeSwitch();
  testMissingDecorationManagerGracefulFallback();
  testConcurrentDetachedHosts();
  return 0;
}
