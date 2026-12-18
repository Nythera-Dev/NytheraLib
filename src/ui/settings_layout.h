#pragma once

#include "config/appearance.h"
#include "render/core/renderer.h"
#include "ui/controls/flex.h"
#include "ui/controls/input.h"
#include "ui/controls/standard_toggle.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

class Button;
class Label;
class Node;

namespace ui {

  enum class FormInputWidth { Short, Medium, Wide };
  [[nodiscard]] float maxFormInputWidth(FormInputWidth tier) noexcept;
  void applyFormInputWidth(Input& input, FormInputWidth tier);
  [[nodiscard]] std::unique_ptr<Flex> wrapFormInput(std::unique_ptr<Input> input, FormInputWidth tier);

  struct SettingsRowProps {
    std::string title;
    std::string subtitle;
    std::unique_ptr<Node> control;
    float scale = 1.0F;
    bool showReset = false;
    std::string resetTooltip = "Reset to default";
    std::function<void()> onReset = nullptr;
    FontWeight titleWeight = FontWeight::Medium;
    FlexJustify justify = FlexJustify::Start;
    float labelIndent = 0.0F;
    float textGap = 2.0F;
    float controlsGap = Style::spaceXs;
    float rowGap = Style::spaceMd;
    float paddingV = Style::spaceXs;
    float minHeight = 0.0F;
  };

  struct SettingsStatusBannerProps {
    std::string message;
    bool error = false;
    float scale = 1.0F;
    std::function<void()> onDismiss = nullptr;
    Flex** out = nullptr;
    Label** messageOut = nullptr;
  };

  // Creates a styled settings card with a bold heading and a vertical body column,
  // returning a non-owning pointer to the body container.
  [[nodiscard]] Flex* makeSettingsCard(
      Flex& parent,
      std::string_view title,
      float scale = 1.0F,
      float fillOpacity = 0.4F
  );

  // Appends a two-column settings row (title + optional subtitle on the left,
  // control + optional reset button on the right) to a settings card body.
  Flex* makeSettingsRow(Flex& cardBody, SettingsRowProps props);

  // Creates a severity-tinted status/error banner with an optional dismiss button.
  [[nodiscard]] std::unique_ptr<Flex> makeSettingsStatusBanner(SettingsStatusBannerProps props);
  void updateSettingsStatusBanner(Flex& banner, Label& message, std::string_view text, bool error);

  // Creates a primary sidebar navigation button matching Nythera settings styling.
  [[nodiscard]] std::unique_ptr<Button> makeSettingsSidebarNavButton(
      std::string_view glyph,
      std::string text,
      float scale,
      bool selected,
      std::function<void()> onClick
  );

  // Creates a clean empty-state card for unpopulated settings categories.
  [[nodiscard]] std::unique_ptr<Flex> makeSettingsEmptyCategoryState(
      std::string title,
      std::string description,
      std::string glyph = "settings",
      float scale = 1.0F
  );

  struct SettingsToggleProps {
    std::string label;
    bool checked = false;
    bool enabled = true;
    StandardToggleSize size = StandardToggleSize::Compact;
    bool retainsFocusOnPointerRelease = false;
    std::string tooltip;
    std::function<void(bool)> onChange;
  };

  // Creates a compact settings toggle with pointer-release focus retention disabled by default.
  [[nodiscard]] std::unique_ptr<StandardToggle> makeSettingsToggle(SettingsToggleProps props);

  // Applies the shared detached window surface fill, corner radius, clipping, and padding.
  void applyDetachedWindowSurface(
      Flex& root,
      PanelTransparencyMode mode,
      float padding = 18.0F,
      float scale = 1.0F
  );

} // namespace ui
