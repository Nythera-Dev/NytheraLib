#include "ui/settings_layout.h"

#include "ui/builders.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/label.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <utility>

namespace ui {

  namespace {
    constexpr float kPrimaryNavGlyphSize = 18.0F;
    constexpr float kPrimaryNavGap = 6.0F;
    constexpr float kPrimaryNavPaddingH = 10.0F;
  } // namespace

  float maxFormInputWidth(FormInputWidth tier) noexcept {
    switch (tier) {
    case FormInputWidth::Short:
      return 140.0F;
    case FormInputWidth::Medium:
      return 360.0F;
    case FormInputWidth::Wide:
      return 580.0F;
    }
    return 360.0F;
  }

  void applyFormInputWidth(Input& input, FormInputWidth tier) {
    input.setControlHeight(Style::controlHeightSm);
    switch (tier) {
    case FormInputWidth::Short:
      input.setMinLayoutWidth(110.0F);
      break;
    case FormInputWidth::Medium:
      input.setMinLayoutWidth(280.0F);
      break;
    case FormInputWidth::Wide:
      input.setMinLayoutWidth(320.0F);
      break;
    }
  }

  std::unique_ptr<Flex> wrapFormInput(std::unique_ptr<Input> input, FormInputWidth tier) {
    applyFormInputWidth(*input, tier);
    input->setFlexGrow(1.0F);
    auto container = std::make_unique<Flex>();
    container->setDirection(FlexDirection::Horizontal);
    container->setAlign(FlexAlign::Center);
    container->setFillWidth(true);
    container->setMaxWidth(maxFormInputWidth(tier));
    container->addChild(std::move(input));
    return container;
  }

  Flex* makeSettingsCard(Flex& parent, std::string_view title, float scale, float fillOpacity) {
    Flex* bodyRaw = nullptr;
    auto card = ui::column(
        {
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale, fillOpacity](Flex& container) {
                  container.setPadding(Style::spaceSm * scale, Style::spaceMd * scale);
                  container.setCardStyle(scale, fillOpacity);
                },
        },
        ui::label({
            .text = std::string(title),
            .fontSize = typographyStyle(TypographyRole::SectionHeading, scale).fontSize,
            .fontWeight = typographyStyle(TypographyRole::SectionHeading, scale).fontWeight,
            .color = colorSpecFromRole(ColorRole::OnSurface),
        }),
        ui::column({
            .out = &bodyRaw,
            .align = FlexAlign::Stretch,
            .gap = Style::spaceSm * scale,
        })
    );
    parent.addChild(std::move(card));
    return bodyRaw;
  }

  Flex* makeSettingsRow(Flex& cardBody, SettingsRowProps props) {
    const float scale = props.scale;
    auto textCol = ui::column({
        .align = FlexAlign::Stretch,
        .gap = props.textGap * scale,
        .flexGrow = 1.0F,
        .configure = [indent = props.labelIndent, scale](Flex& col) {
          if (indent > 0.0F) {
            col.setPadding(0.0F, 0.0F, 0.0F, indent * scale);
          }
        },
    });
    textCol->addChild(
        ui::label({
            .text = std::move(props.title),
            .fontSize = typographyStyle(TypographyRole::Body, scale).fontSize,
            .fontWeight = props.titleWeight,
            .color = colorSpecFromRole(ColorRole::OnSurface),
        })
    );
    if (!props.subtitle.empty()) {
      textCol->addChild(
          ui::label({
              .text = std::move(props.subtitle),
              .fontSize = typographyStyle(TypographyRole::SupportingText, scale).fontSize,
              .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
              .maxLines = 0,
          })
      );
    }

    auto rightCluster = ui::row({
        .align = FlexAlign::Center,
        .gap = props.controlsGap * scale,
    });
    if (props.onReset) {
      auto actions = ui::row(
          {.align = FlexAlign::Center, .gap = Style::spaceSm * scale},
          ui::row(
              {.align = FlexAlign::Center,
               .paddingH = Style::spaceXs * scale,
               .fill = colorSpecFromRole(ColorRole::PrimaryContainer),
               .radius = Style::scaledRadiusSm(scale)},
              ui::label({
                  .text = "Modified",
                  .fontSize = Style::fontSizeCaption * scale,
                  .fontWeight = FontWeight::Bold,
                  .color = colorSpecFromRole(ColorRole::OnPrimaryContainer),
              })
          ),
          ui::button({
              .text = "Reset",
              .fontSize = Style::fontSizeCaption * scale,
              .enabled = props.showReset,
              .variant = ButtonVariant::Ghost,
              .tooltip = std::move(props.resetTooltip),
              .minHeight = Style::controlHeightSm * scale,
              .paddingV = Style::spaceXs * scale,
              .paddingH = Style::spaceSm * scale,
              .radius = Style::scaledRadiusMd(scale),
              .onClick = std::move(props.onReset),
          })
      );
      actions->setOpacity(props.showReset ? 1.0F : 0.0F);
      actions->setHitTestVisible(props.showReset);
      rightCluster->addChild(std::move(actions));
    }
    if (props.control != nullptr) {
      rightCluster->addChild(std::move(props.control));
    }

    auto rowNode = ui::row(
        {
            .align = FlexAlign::Center,
            .justify = props.justify,
            .gap = props.rowGap * scale,
            .configure =
                [scale, paddingV = props.paddingV, minHeight = props.minHeight](Flex& row) {
                  row.setPadding(paddingV * scale, 0.0F);
                  if (minHeight > 0.0F) {
                    row.setMinHeight(minHeight * scale);
                  }
                },
        },
        std::move(textCol),
        std::move(rightCluster)
    );
    Flex* raw = rowNode.get();
    cardBody.addChild(std::move(rowNode));
    return raw;
  }

  void updateSettingsStatusBanner(Flex& banner, Label& message, std::string_view text, bool error) {
    message.setText(text);
    message.setColor(colorSpecFromRole(error ? ColorRole::Error : ColorRole::Secondary));
    banner.setFill(colorSpecFromRole(
        error ? ColorRole::Error : ColorRole::Secondary,
        0.14F /* palette-alpha-exception: The status banner tints the current surface by severity.
                 Opaque container roles change the backdrop and contrast. */
    ));
    banner.setBorder(
        colorSpecFromRole(
            error ? ColorRole::Error : ColorRole::Secondary,
            0.45F /* palette-alpha-exception: The status banner outline blends with the severity
                     tint. No outline role preserves both severity colours. */
        ),
        Style::borderWidth
    );
    banner.setVisible(!text.empty());
  }

  std::unique_ptr<Flex> makeSettingsStatusBanner(SettingsStatusBannerProps props) {
    const float scale = props.scale;
    const bool error = props.error;
    auto banner = ui::row({
        .out = props.out,
        .align = FlexAlign::Center,
        .gap = Style::spaceSm * scale,
        .visible = !props.message.empty(),
        .configure = [scale, error](Flex& row) {
          row.setPadding(Style::spaceXs * scale, Style::spaceSm * scale);
          row.setRadius(Style::scaledRadiusMd(scale));
          row.setFill(colorSpecFromRole(
              error ? ColorRole::Error : ColorRole::Secondary,
              0.14F /* palette-alpha-exception: The status banner tints the current surface by
                       severity. Opaque container roles change the backdrop and contrast. */
          ));
          row.setBorder(
              colorSpecFromRole(
                  error ? ColorRole::Error : ColorRole::Secondary,
                  0.45F /* palette-alpha-exception: The status banner outline blends with the
                           severity tint. No outline role preserves both severity colours. */
              ),
              Style::borderWidth
          );
        },
    });
    auto message = ui::label({
        .out = props.messageOut,
        .text = std::move(props.message),
        .fontSize = Style::fontSizeCaption * scale,
        .fontWeight = FontWeight::Bold,
        .color = colorSpecFromRole(error ? ColorRole::Error : ColorRole::Secondary),
        .maxLines = 3,
        .flexGrow = 1.0F,
    });
    banner->addChild(std::move(message));
    if (props.onDismiss) {
      banner->addChild(
          ui::button({
              .glyph = "close",
              .glyphSize = Style::fontSizeCaption * scale,
              .variant = ButtonVariant::Ghost,
              .minWidth = Style::controlHeightSm * scale,
              .minHeight = Style::controlHeightSm * scale,
              .padding = Style::spaceXs * scale,
              .radius = Style::scaledRadiusSm(scale),
              .onClick = std::move(props.onDismiss),
              .configure = &Button::useForegroundHover,
          })
      );
    }
    return banner;
  }

  std::unique_ptr<Button> makeSettingsSidebarNavButton(
      std::string_view glyph,
      std::string text,
      float scale,
      bool selected,
      std::function<void()> onClick
  ) {
    return ui::button({
        .text = std::move(text),
        .glyph = std::string(glyph),
        .fontSize = Style::fontSizeCaption * scale,
        .glyphSize = kPrimaryNavGlyphSize * scale,
        .contentAlign = ButtonContentAlign::Start,
        .variant = ButtonVariant::Tab,
        .minHeight = Style::controlHeightSm * scale,
        .paddingV = Style::spaceXs * scale,
        .paddingH = kPrimaryNavPaddingH * scale,
        .gap = kPrimaryNavGap * scale,
        .radius = Style::scaledRadiusMd(scale),
        .onClick = std::move(onClick),
        .configure = [selected](Button& button) {
          button.setSelected(selected);
          if (button.label() != nullptr) {
            button.label()->setFontWeight(FontWeight::Bold);
          }
          button.setTabStop(false);
        },
    });
  }

  std::unique_ptr<Flex> makeSettingsEmptyCategoryState(
      std::string title,
      std::string description,
      std::string glyph,
      float scale
  ) {
    return ui::column(
        {
            .align = FlexAlign::Center,
            .justify = FlexJustify::Center,
            .gap = Style::spaceSm * scale,
            .configure =
                [scale](Flex& container) {
                  container.setPadding(Style::spaceLg * scale, Style::spaceLg * scale);
                  container.setCardStyle(scale, 0.4F);
                },
        },
        ui::glyph({
            .glyph = std::move(glyph),
            .glyphSize = 28.0F * scale,
            .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
        }),
        ui::label({
            .text = std::move(title),
            .fontSize = Style::fontSizeTitle * scale,
            .fontWeight = FontWeight::Bold,
            .color = colorSpecFromRole(ColorRole::OnSurface),
            .textAlign = TextAlign::Center,
        }),
        ui::label({
            .text = std::move(description),
            .fontSize = Style::fontSizeCaption * scale,
            .color = colorSpecFromRole(ColorRole::OnSurfaceVariant),
            .maxLines = 0,
            .textAlign = TextAlign::Center,
        })
    );
  }

  std::unique_ptr<StandardToggle> makeSettingsToggle(SettingsToggleProps props) {
    auto toggle = std::make_unique<StandardToggle>(StandardToggleVariant::Horizontal, props.size);
    toggle->setLabel(props.label);
    toggle->setCheckedImmediate(props.checked);
    toggle->setEnabled(props.enabled);
    toggle->setRetainsFocusOnPointerRelease(props.retainsFocusOnPointerRelease);
    if (!props.tooltip.empty()) {
      toggle->setTooltip(std::move(props.tooltip));
    }
    if (props.onChange) {
      toggle->setOnChange(std::move(props.onChange));
    }
    return toggle;
  }

  void
  applyDetachedWindowSurface(Flex& root, PanelTransparencyMode mode, float padding, float scale) {
    root.setFill(colorSpecFromRole(
        ColorRole::SurfaceContainerLow,
        detachedPanelBackgroundOpacityForTransparencyMode(mode)
    ));
    root.setRadius(Style::scaledRadiusMd(scale));
    root.clearBorder();
    root.setClipChildren(true);
    root.setPadding(padding * scale);
  }

} // namespace ui
