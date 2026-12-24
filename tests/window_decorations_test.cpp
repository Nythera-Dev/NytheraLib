#include "test_check.h"
#include "ui/controls/button.h"
#include "ui/window/window_decoration_strip.h"
#include "ui/window/window_decorations.h"

namespace {

  using ui::DesktopDecorationPolicy;
  using ui::WindowDecorationsMode;

  void testDesktopDetection() {
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.xdgCurrentDesktop = "KDE"})
        == DesktopDecorationPolicy::PreferServerSide
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.xdgSessionDesktop = "plasma"})
        == DesktopDecorationPolicy::PreferServerSide
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.xdgCurrentDesktop = "GNOME"})
        == DesktopDecorationPolicy::PreferClientSide
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.xdgCurrentDesktop = "ubuntu:GNOME"})
        == DesktopDecorationPolicy::PreferClientSide
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.umbrielSocket = "/run/user/1000/umbriel.sock"})
        == DesktopDecorationPolicy::Frameless
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.hyprlandSignature = "sig"})
        == DesktopDecorationPolicy::Frameless
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.niriSocket = "/run/user/1000/niri.sock"})
        == DesktopDecorationPolicy::Frameless
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.swaySocket = "/run/user/1000/sway.sock"})
        == DesktopDecorationPolicy::Frameless
    );
    TEST_CHECK(
        ui::detectDesktopDecorationPolicy({.mangoSignature = "mango"})
        == DesktopDecorationPolicy::Frameless
    );
    TEST_CHECK(ui::detectDesktopDecorationPolicy({}) == DesktopDecorationPolicy::Frameless);
  }

  void testModeTokens() {
    TEST_CHECK(ui::parseWindowDecorationsMode("auto") == WindowDecorationsMode::Auto);
    TEST_CHECK(ui::parseWindowDecorationsMode("on") == WindowDecorationsMode::On);
    TEST_CHECK(ui::parseWindowDecorationsMode("ON") == WindowDecorationsMode::On);
    TEST_CHECK(ui::parseWindowDecorationsMode("off") == WindowDecorationsMode::Off);
    TEST_CHECK(ui::parseWindowDecorationsMode("OFF") == WindowDecorationsMode::Off);
    TEST_CHECK(ui::parseWindowDecorationsMode("unknown") == WindowDecorationsMode::Auto);
    TEST_CHECK(ui::windowDecorationsModeToken(WindowDecorationsMode::Auto) == "auto");
    TEST_CHECK(ui::windowDecorationsModeToken(WindowDecorationsMode::On) == "on");
    TEST_CHECK(ui::windowDecorationsModeToken(WindowDecorationsMode::Off) == "off");
  }

  void testResolutionMatrix() {
    // Auto on KDE Plasma
    {
      const auto ssd = ui::resolveWindowDecorations(
          WindowDecorationsMode::Auto,
          DesktopDecorationPolicy::PreferServerSide,
          ToplevelDecorationMode::ServerSide
      );
      TEST_CHECK(ssd.requestedPreference == ToplevelDecorationPreference::ServerSide);
      TEST_CHECK(!ssd.showClientDecorationStrip);

      const auto csd = ui::resolveWindowDecorations(
          WindowDecorationsMode::Auto,
          DesktopDecorationPolicy::PreferServerSide,
          ToplevelDecorationMode::ClientSide
      );
      TEST_CHECK(csd.requestedPreference == ToplevelDecorationPreference::ServerSide);
      TEST_CHECK(csd.showClientDecorationStrip);
    }

    // Auto on GNOME
    {
      const auto csd = ui::resolveWindowDecorations(
          WindowDecorationsMode::Auto,
          DesktopDecorationPolicy::PreferClientSide,
          ToplevelDecorationMode::ClientSide
      );
      TEST_CHECK(csd.requestedPreference == ToplevelDecorationPreference::ClientSide);
      TEST_CHECK(csd.showClientDecorationStrip);

      const auto forcedSsd = ui::resolveWindowDecorations(
          WindowDecorationsMode::Auto,
          DesktopDecorationPolicy::PreferClientSide,
          ToplevelDecorationMode::ServerSide
      );
      TEST_CHECK(!forcedSsd.showClientDecorationStrip);
    }

    // Auto on tiling compositors
    {
      const auto frameless = ui::resolveWindowDecorations(
          WindowDecorationsMode::Auto,
          DesktopDecorationPolicy::Frameless,
          ToplevelDecorationMode::ClientSide
      );
      TEST_CHECK(frameless.requestedPreference == ToplevelDecorationPreference::ClientSide);
      TEST_CHECK(!frameless.showClientDecorationStrip);
    }

    // Explicit On / Off
    {
      const auto onWithoutSsd = ui::resolveWindowDecorations(
          WindowDecorationsMode::On,
          DesktopDecorationPolicy::Frameless,
          ToplevelDecorationMode::Unknown
      );
      TEST_CHECK(onWithoutSsd.requestedPreference == ToplevelDecorationPreference::ServerSide);
      TEST_CHECK(onWithoutSsd.showClientDecorationStrip);

      const auto onWithSsd = ui::resolveWindowDecorations(
          WindowDecorationsMode::On,
          DesktopDecorationPolicy::Frameless,
          ToplevelDecorationMode::ServerSide
      );
      TEST_CHECK(!onWithSsd.showClientDecorationStrip);

      const auto off = ui::resolveWindowDecorations(
          WindowDecorationsMode::Off,
          DesktopDecorationPolicy::PreferServerSide,
          ToplevelDecorationMode::ClientSide
      );
      TEST_CHECK(off.requestedPreference == ToplevelDecorationPreference::ClientSide);
      TEST_CHECK(!off.showClientDecorationStrip);
    }
  }

  void testDecorationStripState() {
    ui::WindowDecorationStrip strip;
    TEST_CHECK(strip.minimizeButton() != nullptr);
    TEST_CHECK(strip.maximizeButton() != nullptr);
    TEST_CHECK(strip.closeButton() != nullptr);

    strip.sync(
        WindowDecorationsMode::Off,
        DesktopDecorationPolicy::PreferClientSide,
        nullptr,
        false
    );
    TEST_CHECK(!strip.visible());

    strip.sync(
        WindowDecorationsMode::Auto,
        DesktopDecorationPolicy::PreferClientSide,
        nullptr,
        false
    );
    TEST_CHECK(strip.visible());

    strip.setMaximizedState(false);
    strip.setMaximizedState(true);
  }

} // namespace

int main() {
  testDesktopDetection();
  testModeTokens();
  testResolutionMatrix();
  testDecorationStripState();
  return 0;
}
