#pragma once

#include "config/config_poll_source.h"
#include "core/toml.h"
#include "theme/application_theme_overrides.h"
#include "theme/palette_download.h"
#include "theme/shared_appearance.h"
#include "theme/theme_service.h"
#include "theme/wallpaper_palette_decoder.h"
#include "ui/palette.h"

#include <filesystem>
#include <functional>
#include <string>

namespace nythera::theme {

  // High-level shared theming coordinator for Nythera applications.
  // Composes SharedAppearance (file watching & Shell inheritance), ThemeService
  // (palette resolution, overrides, transitions, auto day/night), and a single
  // PollSource to register with MainLoop.
  class ApplicationTheme {
  public:
    using ShellReloadCallback = std::function<void(const toml::table& merged)>;

    explicit ApplicationTheme(PaletteDownload download = {}, WallpaperPaletteDecoder decode = {});

    ApplicationTheme(const ApplicationTheme&) = delete;
    ApplicationTheme& operator=(const ApplicationTheme&) = delete;

    // Snaps immediately to the resolved theme (used at startup).
    void apply();

    // Re-resolves the theme (cross-fading by default).
    void reload(bool animate = true);

    // Updates per-application theme overrides and watches overrides.themeFile for live edits.
    void setOverrides(ApplicationThemeOverrides overrides, bool animate = true);
    [[nodiscard]] const ApplicationThemeOverrides& overrides() const noexcept;

    void setChangeCallback(ThemeService::ChangeCallback callback);
    void setShellReloadCallback(ShellReloadCallback callback);

    [[nodiscard]] SharedAppearance& appearance() noexcept { return m_appearance; }
    [[nodiscard]] const SharedAppearance& appearance() const noexcept { return m_appearance; }

    [[nodiscard]] ThemeService& themeService() noexcept { return m_themeService; }
    [[nodiscard]] const ThemeService& themeService() const noexcept { return m_themeService; }

    [[nodiscard]] const Palette& darkPalette() const noexcept {
      return m_themeService.darkPalette();
    }
    [[nodiscard]] const Palette& lightPalette() const noexcept {
      return m_themeService.lightPalette();
    }
    [[nodiscard]] bool exportTheme(const std::filesystem::path& path, std::string& error) const;

    // Single PollSource to register in MainLoop alongside TimerPollSource
    // (and HttpClientPollSource when using HttpClient for community palettes).
    [[nodiscard]] PollSource& pollSource() noexcept { return m_pollSource; }

  private:
    SharedAppearance m_appearance;
    ThemeService m_themeService;
    ConfigPollSource<SharedAppearance> m_pollSource{m_appearance};
    ShellReloadCallback m_onShellReload;
  };

} // namespace nythera::theme
