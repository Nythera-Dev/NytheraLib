#pragma once

#include "config/appearance.h"
#include "config/schema/field.h"

namespace nythera::config::schema {
  const Schema<LocationConfig>& locationSchema();
  const Schema<KeybindsConfig>& keybindsSchema();
  const Schema<ThemeConfig>& themeSchema();
  // Parses a name-keyed [custom_colors] map (bare string or { color, color_dark,
  // color_light, blend } table). Appends valid entries to `out`; entries and keys
  // of the wrong type are skipped with a warning under `path`.
  void parseCustomColorsMap(
      const toml::table& map,
      std::vector<ThemeConfig::TemplateColorConfig>& out,
      std::string_view path,
      Diagnostics& diag
  );
  // Adds entries from `additional` whose names are not already in `into`.
  void appendUniqueCustomColors(
      std::vector<ThemeConfig::TemplateColorConfig>& into,
      std::vector<ThemeConfig::TemplateColorConfig> additional
  );
  const Schema<AccessibilityConfig>& accessibilitySchema();
} // namespace nythera::config::schema
