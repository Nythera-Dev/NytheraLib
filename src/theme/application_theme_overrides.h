#pragma once

#include "config/appearance.h"
#include "core/toml.h"
#include "render/core/color.h"
#include "render/core/color_role.h"

#include <filesystem>
#include <map>
#include <optional>
#include <string_view>

namespace nythera::theme {

  // Canonical per-application theme overrides stored under [theme] in an application's config:
  //   [theme]
  //   inherit_shell = true
  //   mode = "dark" | "light" | "auto"   (optional override)
  //   theme_file = "/path/to/palette.json"
  //
  //   [theme.colors]
  //   primary = "#e41951"
  struct ApplicationThemeOverrides {
    bool inheritShellTheme = true;
    std::optional<ThemeMode> modeOverride;
    std::filesystem::path themeFile;
    std::map<ColorRole, Color> colorOverrides;

    bool operator==(const ApplicationThemeOverrides&) const = default;
  };

  // Reads [theme].inherit_shell, [theme].mode, [theme].theme_file, and
  // [theme.colors].<role_token> from an application's TOML root table.
  // Invalid or unrecognised entries are skipped so callers retain safe defaults.
  [[nodiscard]] ApplicationThemeOverrides readApplicationThemeOverrides(const toml::table& root);

  [[nodiscard]] std::optional<ThemeMode> parseThemeModeOverride(std::string_view value) noexcept;
  [[nodiscard]] std::string_view themeModeToken(ThemeMode mode) noexcept;

} // namespace nythera::theme
