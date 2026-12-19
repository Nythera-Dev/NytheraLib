#include "ui/settings/application_branding_settings.h"

#include "ui/builders.h"
#include "ui/controls/select.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <string>
#include <utility>
#include <vector>

namespace ui {

  std::unique_ptr<Select>
  makeApplicationBrandingSelect(const ApplicationBrandingSettingsProps& props) {
    std::vector<std::string> labels;
    labels.reserve(kApplicationBrandingOptions.size());
    for (const auto& option : kApplicationBrandingOptions) {
      labels.emplace_back(option.label);
    }

    auto control = ui::select({
        .out = props.selectOut,
        .options = std::move(labels),
        .selectedIndex = applicationBrandingModeIndex(props.currentMode),
        .fontSize = Style::fontSizeCaption * props.scale,
        .controlHeight = Style::controlHeightSm * props.scale,
        .enabled = props.enabled,
        .width = kApplicationBrandingSelectWidth * props.scale,
        .onSelectionChanged = [onChange = props.onChange](std::size_t index, std::string_view) {
          if (!onChange || index >= kApplicationBrandingOptions.size()) {
            return;
          }
          onChange(kApplicationBrandingOptions[index].mode);
        },
    });
    return control;
  }

  SettingsRowProps makeApplicationBrandingSettingsRowProps(ApplicationBrandingSettingsProps props) {
    auto control = makeApplicationBrandingSelect(props);
    const bool showReset = props.showReset.value_or(
        props.enabled && props.currentMode != kDefaultApplicationBrandingMode
    );
    std::function<void()> onReset = std::move(props.onReset);
    if (!onReset && props.onChange) {
      onReset = [onChange = props.onChange] { onChange(kDefaultApplicationBrandingMode); };
    }

    return SettingsRowProps{
        .title = std::string(kApplicationBrandingSettingTitle),
        .subtitle = std::string(kApplicationBrandingSettingSubtitle),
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

  Flex* addApplicationBrandingSettingsRow(Flex& cardBody, ApplicationBrandingSettingsProps props) {
    return makeSettingsRow(cardBody, makeApplicationBrandingSettingsRowProps(std::move(props)));
  }

  SettingsSearchEntry makeApplicationBrandingSearchEntry(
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
        .title = std::string(kApplicationBrandingSettingTitle),
        .subtitle = std::string(kApplicationBrandingSettingSubtitle),
        .keywords = std::string(kApplicationBrandingSearchKeywords),
    };
  }

} // namespace ui
