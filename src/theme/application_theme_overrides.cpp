#include "theme/application_theme_overrides.h"

#include "ui/palette.h"
#include "util/string_utils.h"

#include <string>

namespace nythera::theme {

  std::optional<ThemeMode> parseThemeModeOverride(std::string_view value) noexcept {
    const std::string normalized = StringUtils::toLower(StringUtils::trim(value));
    for (const auto& option : kThemeModes) {
      if (normalized == option.key) {
        return option.value;
      }
    }
    return std::nullopt;
  }

  std::string_view themeModeToken(ThemeMode mode) noexcept {
    for (const auto& option : kThemeModes) {
      if (option.value == mode) {
        return option.key;
      }
    }
    return "dark";
  }

  ApplicationThemeOverrides readApplicationThemeOverrides(const toml::table& root) {
    ApplicationThemeOverrides result;
    const auto* theme = root["theme"].as_table();
    if (theme == nullptr) {
      return result;
    }

    result.inheritShellTheme = (*theme)["inherit_shell"].value_or(true);

    if (const auto modeStr = (*theme)["mode"].value_exact<std::string_view>()) {
      result.modeOverride = parseThemeModeOverride(*modeStr);
    }

    if (const auto path = (*theme)["theme_file"].value_exact<std::string_view>()) {
      result.themeFile = std::filesystem::path(*path);
    }

    if (const auto* colors = (*theme)["colors"].as_table()) {
      for (const auto& [key, node] : *colors) {
        const auto role = colorRoleFromToken(key.str());
        if (!role.has_value()) {
          continue;
        }
        const auto value = node.value_exact<std::string_view>();
        if (!value.has_value()) {
          continue;
        }
        Color parsed{};
        if (tryParseHexColor(StringUtils::trim(*value), parsed)) {
          result.colorOverrides.insert_or_assign(*role, parsed);
        }
      }
    }

    return result;
  }

} // namespace nythera::theme
