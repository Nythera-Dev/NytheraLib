#pragma once

#include "ui/controls/branded_application_bar.h"
#include "ui/settings/settings_search.h"
#include "ui/settings_layout.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class Flex;
class Select;

namespace ui {

  inline constexpr std::string_view kApplicationBrandingSettingTitle = "Branding";
  inline constexpr std::string_view kApplicationBrandingSettingSubtitle;
  inline constexpr std::string_view kApplicationBrandingSearchKeywords =
      "branding wordmark logo compact full off header application bar name only";
  inline constexpr float kApplicationBrandingSelectWidth = 195.0F;

  struct ApplicationBrandingSettingsProps {
    ApplicationBrandingMode currentMode = kDefaultApplicationBrandingMode;
    float scale = 1.0F;
    bool enabled = true;
    std::optional<bool> showReset;
    std::function<void(ApplicationBrandingMode)> onChange;
    std::function<void()> onReset;
    Select** selectOut = nullptr;
  };

  [[nodiscard]] std::unique_ptr<Select>
  makeApplicationBrandingSelect(const ApplicationBrandingSettingsProps& props);

  [[nodiscard]] SettingsRowProps
  makeApplicationBrandingSettingsRowProps(ApplicationBrandingSettingsProps props);

  Flex* addApplicationBrandingSettingsRow(Flex& cardBody, ApplicationBrandingSettingsProps props);

  [[nodiscard]] SettingsSearchEntry makeApplicationBrandingSearchEntry(
      std::string categoryId,
      std::string categoryLabel,
      std::string groupId,
      std::string groupLabel,
      std::string settingKey
  );

} // namespace ui
