#include "ui/settings/window_decorations_settings.h"

#include "ui/builders.h"
#include "ui/controls/select.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <array>
#include <utility>
#include <vector>

namespace ui {

  namespace {
    struct Option {
      WindowDecorationsMode mode;
      std::string_view label;
    };

    constexpr std::array<Option, 3> kOptions{{
        {WindowDecorationsMode::Auto, "Auto"},
        {WindowDecorationsMode::On, "On"},
        {WindowDecorationsMode::Off, "Off"},
    }};

    std::size_t modeIndex(WindowDecorationsMode mode) noexcept {
      for (std::size_t i = 0; i < kOptions.size(); ++i) {
        if (kOptions[i].mode == mode) {
          return i;
        }
      }
      return 0;
    }
  } // namespace

  std::unique_ptr<Select> makeWindowDecorationsSelect(const WindowDecorationsSettingsProps& props) {
    std::vector<std::string> labels;
    labels.reserve(kOptions.size());
    for (const auto& opt : kOptions) {
      labels.emplace_back(opt.label);
    }
    return ui::select({
        .out = props.selectOut,
        .options = std::move(labels),
        .selectedIndex = modeIndex(props.currentMode),
        .fontSize = Style::fontSizeCaption * props.scale,
        .controlHeight = Style::controlHeightSm * props.scale,
        .enabled = props.enabled,
        .width = kWindowDecorationsSelectWidth * props.scale,
        .onSelectionChanged = [onChange = props.onChange](std::size_t index, std::string_view) {
          if (onChange && index < kOptions.size()) {
            onChange(kOptions[index].mode);
          }
        },
    });
  }

  SettingsRowProps makeWindowDecorationsSettingsRowProps(WindowDecorationsSettingsProps props) {
    auto control = makeWindowDecorationsSelect(props);
    const bool showReset =
        props.showReset.value_or(props.enabled && props.currentMode != WindowDecorationsMode::Auto);
    std::function<void()> onReset = std::move(props.onReset);
    if (!onReset && props.onChange) {
      onReset = [onChange = props.onChange] { onChange(WindowDecorationsMode::Auto); };
    }

    return SettingsRowProps{
        .title = std::string(kWindowDecorationsSettingTitle),
        .subtitle = std::string(kWindowDecorationsSettingSubtitle),
        .control = std::move(control),
        .scale = props.scale,
        .showReset = showReset,
        .onReset = std::move(onReset),
        .titleWeight = typographyStyle(TypographyRole::Body, props.scale).fontWeight,
        .justify = FlexJustify::SpaceBetween,
        .labelIndent = 0.0F,
        .textGap = Style::spaceXs,
        .controlsGap = Style::spaceSm,
        .rowGap = Style::spaceXs,
        .paddingV = 2.0F,
        .minHeight = Style::controlHeight,
    };
  }

  Flex* addWindowDecorationsSettingsRow(Flex& cardBody, WindowDecorationsSettingsProps props) {
    return makeSettingsRow(cardBody, makeWindowDecorationsSettingsRowProps(std::move(props)));
  }

  SettingsSearchEntry makeWindowDecorationsSearchEntry(
      std::string categoryId,
      std::string categoryLabel,
      std::string groupId,
      std::string groupLabel,
      std::string settingKey
  ) {
    return SettingsSearchEntry{
        .categoryId = std::move(categoryId),
        .categoryLabel = std::move(categoryLabel),
        .groupId = std::move(groupId),
        .groupLabel = std::move(groupLabel),
        .settingKey = std::move(settingKey),
        .title = std::string(kWindowDecorationsSettingTitle),
        .subtitle = std::string(kWindowDecorationsSettingSubtitle),
        .keywords = std::string(kWindowDecorationsSearchKeywords),
    };
  }

} // namespace ui
