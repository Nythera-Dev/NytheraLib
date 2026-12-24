#include "theme/application_theme.h"

#include "theme/fixed_palette_json.h"

#include <utility>

namespace nythera::theme {

  ApplicationTheme::ApplicationTheme(PaletteDownload download, WallpaperPaletteDecoder decode)
      : m_themeService(m_appearance, std::move(download), std::move(decode)) {
    m_appearance.setReloadCallback([this](bool appearanceChanged, const toml::table& merged) {
      if (appearanceChanged) {
        m_themeService.onConfigReload();
      }
      if (m_onShellReload) {
        m_onShellReload(merged);
      }
    });
  }

  void ApplicationTheme::apply() { m_themeService.apply(); }

  void ApplicationTheme::reload(bool animate) {
    if (animate) {
      m_themeService.onConfigReload();
    } else {
      m_themeService.apply();
    }
  }

  void ApplicationTheme::setOverrides(ApplicationThemeOverrides overrides, bool animate) {
    m_appearance.setExtraWatchFile(overrides.themeFile);
    m_themeService.setApplicationOverrides(std::move(overrides), animate);
  }

  const ApplicationThemeOverrides& ApplicationTheme::overrides() const noexcept {
    return m_themeService.applicationOverrides();
  }

  void ApplicationTheme::setChangeCallback(ThemeService::ChangeCallback callback) {
    m_themeService.setChangeCallback(std::move(callback));
  }

  void ApplicationTheme::setShellReloadCallback(ShellReloadCallback callback) {
    m_onShellReload = std::move(callback);
  }

  bool ApplicationTheme::exportTheme(const std::filesystem::path& path, std::string& error) const {
    return writePaletteFile(
        path,
        m_themeService.darkPalette(),
        m_themeService.lightPalette(),
        &error
    );
  }

} // namespace nythera::theme
