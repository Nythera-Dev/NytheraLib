#pragma once

#include "wayland/toplevel_surface.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace ui {

  enum class WindowDecorationsMode : std::uint8_t { Auto, On, Off };

  [[nodiscard]] WindowDecorationsMode parseWindowDecorationsMode(std::string_view value) noexcept;
  [[nodiscard]] std::string_view windowDecorationsModeToken(WindowDecorationsMode mode) noexcept;

  struct DesktopEnvironmentInfo {
    std::string umbrielSocket;
    std::string hyprlandSignature;
    std::string niriSocket;
    std::string swaySocket;
    std::string mangoSignature;
    std::string xdgCurrentDesktop;
    std::string xdgSessionDesktop;
    std::string desktopSession;
  };

  enum class DesktopDecorationPolicy : std::uint8_t {
    PreferServerSide,
    PreferClientSide,
    Frameless,
  };

  struct ResolvedWindowDecorations {
    ToplevelDecorationPreference requestedPreference = ToplevelDecorationPreference::ClientSide;
    bool showClientDecorationStrip = false;
  };

  [[nodiscard]] DesktopEnvironmentInfo currentDesktopEnvironmentInfo();
  [[nodiscard]] DesktopDecorationPolicy
  detectDesktopDecorationPolicy(const DesktopEnvironmentInfo& env);
  [[nodiscard]] ResolvedWindowDecorations resolveWindowDecorations(
      WindowDecorationsMode mode,
      DesktopDecorationPolicy desktopPolicy,
      ToplevelDecorationMode negotiatedMode
  );

} // namespace ui
