#pragma once

#include "ui/settings/settings_search.h"
#include "ui/settings_layout.h"
#include "ui/window/window_decorations.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

class Flex;
class Select;

namespace ui {

  inline constexpr std::string_view kWindowDecorationsSettingTitle = "Window decorations";
  inline constexpr std::string_view kWindowDecorationsSettingSubtitle =
      "Auto uses KDE's title bar, the app strip on GNOME, and frameless on tiling desktops.";
  inline constexpr std::string_view kWindowDecorationsSearchKeywords =
      "window decorations title bar csd ssd kde gnome frameless auto on off";
  inline constexpr float kWindowDecorationsSelectWidth = 195.0F;

  struct WindowDecorationsSettingsProps {
    WindowDecorationsMode currentMode = WindowDecorationsMode::Auto;
    float scale = 1.0F;
    bool enabled = true;
    std::optional<bool> showReset;
    std::function<void(WindowDecorationsMode)> onChange;
    std::function<void()> onReset;
    Select** selectOut = nullptr;
  };

  [[nodiscard]] std::unique_ptr<Select>
  makeWindowDecorationsSelect(const WindowDecorationsSettingsProps& props);

  [[nodiscard]] SettingsRowProps
  makeWindowDecorationsSettingsRowProps(WindowDecorationsSettingsProps props);

  Flex* addWindowDecorationsSettingsRow(Flex& cardBody, WindowDecorationsSettingsProps props);

  [[nodiscard]] SettingsSearchEntry makeWindowDecorationsSearchEntry(
      std::string categoryId,
      std::string categoryLabel,
      std::string groupId,
      std::string groupLabel,
      std::string settingKey
  );

} // namespace ui
