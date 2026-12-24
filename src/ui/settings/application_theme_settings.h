#pragma once

#include "config/appearance.h"
#include "render/core/color.h"
#include "render/core/color_role.h"
#include "theme/application_theme_overrides.h"
#include "ui/settings/settings_disclosure.h"
#include "ui/settings/settings_search.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Flex;

namespace ui {

  struct ApplicationThemePaletteGroup {
    std::string_view prefix;
    std::string_view title;
  };

  inline constexpr ApplicationThemePaletteGroup kApplicationThemePaletteGroups[]{
      {"primary", "Primary"},
      {"secondary", "Secondary"},
      {"tertiary", "Tertiary"},
      {"error", "Error"},
      {"surface", "Surfaces"},
      {"", "Interaction and effects"},
  };

  [[nodiscard]] const ApplicationThemePaletteGroup&
  applicationThemePaletteGroup(std::string_view roleToken) noexcept;

  struct ApplicationThemeSettingsProps {
    nythera::theme::ApplicationThemeOverrides overrides;
    float scale = 1.0F;
    std::string scopeKey = "appearance";
    std::string applicationName = "Application";
    std::string defaultExportFilename = "Nythera-Theme.json";
    std::string importTitle = "Import theme";
    std::string exportTitle = "Export theme";
    bool modifiedOnly = false;
    std::function<bool(std::string_view)> matchesFilter;

    SettingsDisclosureState* disclosureState = nullptr;
    std::function<void()> onDisclosureChanged;

    // Theme override mutations
    std::function<void(bool inheritShell)> onInheritShellChanged;
    std::function<void(std::optional<ThemeMode> mode)> onModeOverrideChanged;
    std::function<void(const std::filesystem::path& path)> onThemeFileChanged;
    std::function<void()> onThemeFileReset;
    std::function<bool(const std::filesystem::path& path, std::string& error)> onExportTheme;
    std::function<void(ColorRole role, const Color& color)> onColorOverrideChanged;
    std::function<void(ColorRole role)> onColorOverrideReset;
    std::function<void()> onClearAllColorOverrides;

    // Host dialogs & feedback
    std::function<void(
        bool saveMode,
        const std::vector<std::string>& extensions,
        std::string defaultFilename,
        std::string title,
        std::function<void(const std::filesystem::path&)> onSelected
    )>
        chooseFile;
    std::function<void(std::string title, Color initialColor, std::function<void(Color)> onPicked)>
        pickColor;
    std::function<void(std::string message, bool isError)> showStatus;
  };

  // Appends the standard "Inherit Nythera Shell appearance", "Theme mode", and
  // "Custom theme file" (Import / Export / Reset) rows into a Theme card body.
  void addApplicationThemeSettingsRows(Flex& cardBody, const ApplicationThemeSettingsProps& props);

  // Appends the "Reset all colours" button and 6 collapsible colour-role override groups
  // into a Colour overrides card body.
  void
  addApplicationThemeColorOverrideRows(Flex& cardBody, const ApplicationThemeSettingsProps& props);

  // Search index entries for the shared Theme and Colour overrides settings.
  [[nodiscard]] std::vector<SettingsSearchEntry> makeApplicationThemeSearchEntries(
      const std::string& categoryId,
      const std::string& categoryLabel,
      const std::string& themeGroupId = "theme",
      const std::string& themeGroupLabel = "Theme",
      const std::string& colorsGroupId = "colors",
      const std::string& colorsGroupLabel = "Colour overrides"
  );

} // namespace ui
