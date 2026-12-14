#pragma once

#include "wayland/surface.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

struct wl_array;
struct wl_output;
struct xdg_dialog_v1;
struct xdg_surface;
struct xdg_toplevel;
struct xdg_wm_dialog_v1;
struct zxdg_toplevel_decoration_v1;

enum class ToplevelDecorationPreference : std::uint8_t {
  Unset,
  ClientSide,
  ServerSide,
};

enum class ToplevelDecorationMode : std::uint8_t {
  Unknown,
  ClientSide,
  ServerSide,
};

struct ToplevelSurfaceConfig {
  std::uint32_t width = 720;
  std::uint32_t height = 480;
  std::uint32_t minWidth = 0;
  std::uint32_t minHeight = 0;
  std::uint32_t maxWidth = 0;
  std::uint32_t maxHeight = 0;
  xdg_toplevel* parent = nullptr;
  std::string title = "Nythera";
  const char* appId = "dev.nythera.Nythera";
  bool maximized = false;
  bool enableDecorationNegotiation = false;
  ToplevelDecorationPreference decorationPreference = ToplevelDecorationPreference::Unset;
};

class ToplevelSurface : public Surface {
public:
  explicit ToplevelSurface(WaylandConnection& connection);
  ~ToplevelSurface() override;

  using Surface::initialize;
  bool initialize() override { return false; }
  bool initialize(wl_output* output, const ToplevelSurfaceConfig& config);

  void setClosedCallback(std::function<void()> callback);
  void setCloseRequestCallback(std::function<bool()> callback);
  void setSuspendedCallback(std::function<void(bool)> callback);
  void setDecorationModeCallback(std::function<void(ToplevelDecorationMode)> callback);
  void setTitle(std::string_view title);
  void setMinSize(std::uint32_t minWidth, std::uint32_t minHeight);
  void setMaximized(bool maximized);
  void setMinimized();
  void setDecorationPreference(ToplevelDecorationPreference preference);
  [[nodiscard]] bool isMaximized() const noexcept { return m_maximized; }
  [[nodiscard]] ToplevelDecorationMode decorationMode() const noexcept { return m_decorationMode; }
  [[nodiscard]] std::uint32_t floatingWidth() const noexcept { return m_floatingWidth; }
  [[nodiscard]] std::uint32_t floatingHeight() const noexcept { return m_floatingHeight; }
  // Resize a floating toplevel by committing a new client-selected buffer size.
  void resizeClient(std::uint32_t width, std::uint32_t height);
  struct ModalHintDeleter {
    void operator()(xdg_wm_dialog_v1* manager) const;
    void operator()(xdg_dialog_v1* dialog) const;
  };
  using ModalManager = std::unique_ptr<xdg_wm_dialog_v1, ModalHintDeleter>;
  using ModalHint = std::unique_ptr<xdg_dialog_v1, ModalHintDeleter>;
  [[nodiscard]] static ModalManager bindModalManager(WaylandConnection& connection);
  [[nodiscard]] ModalHint createModalHint(xdg_wm_dialog_v1* manager) const;
  void beginMove(std::uint32_t serial);
  void beginResize(std::uint32_t serial);

  [[nodiscard]] xdg_surface* xdgSurface() const noexcept { return m_xdgSurface; }
  [[nodiscard]] xdg_toplevel* xdgToplevel() const noexcept { return m_toplevel; }

  static void handleXdgSurfaceConfigure(void* data, xdg_surface* surface, std::uint32_t serial);
  static void handleToplevelConfigure(
      void* data,
      xdg_toplevel* toplevel,
      std::int32_t width,
      std::int32_t height,
      wl_array* states
  );
  static void handleToplevelClose(void* data, xdg_toplevel* toplevel);
  static void handleToplevelConfigureBounds(
      void* data,
      xdg_toplevel* toplevel,
      std::int32_t width,
      std::int32_t height
  );
  static void
  handleToplevelWmCapabilities(void* data, xdg_toplevel* toplevel, wl_array* capabilities);
  static void handleDecorationConfigure(
      void* data,
      zxdg_toplevel_decoration_v1* decoration,
      std::uint32_t mode
  );

private:
  void destroyRoleObjects();

  xdg_surface* m_xdgSurface = nullptr;
  xdg_toplevel* m_toplevel = nullptr;
  zxdg_toplevel_decoration_v1* m_decoration = nullptr;
  std::function<void()> m_closedCallback;
  std::function<bool()> m_closeRequestCallback;
  std::function<void(bool)> m_suspendedCallback;
  std::function<void(ToplevelDecorationMode)> m_decorationModeCallback;
  bool m_suspended = false;
  bool m_maximized = false;
  ToplevelDecorationMode m_decorationMode = ToplevelDecorationMode::Unknown;
  std::optional<ToplevelDecorationMode> m_pendingDecorationMode;
  std::optional<ToplevelDecorationPreference> m_requestedDecorationPreference;
  std::uint32_t m_pendingWidth = 0;
  std::uint32_t m_pendingHeight = 0;
  std::uint32_t m_floatingWidth = 0;
  std::uint32_t m_floatingHeight = 0;
  std::int32_t m_lastToplevelWidth = 0;
  std::int32_t m_lastToplevelHeight = 0;
};
