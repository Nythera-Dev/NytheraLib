#include "ui/views/sidebar_pane.h"

#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"

#include <algorithm>

namespace ui {

  void styleSidebarPane(Flex& pane, const SidebarPaneStyle& style) {
    pane.setDirection(FlexDirection::Vertical);
    pane.setAlign(FlexAlign::Stretch);
    pane.setGap(style.gap);
    pane.setPadding(style.padding);
    pane.setFill(colorSpecFromRole(style.fillRole, style.fillOpacity));
    if (style.borderWidth > 0.0F) {
      pane.setBorder(colorSpecFromRole(style.borderRole, style.borderOpacity), style.borderWidth);
    }
    pane.setRadius(style.radius);
    pane.setClipChildren(true);
  }

  void SidebarSectionNodes::setExpanded(bool nextExpanded) {
    expanded = nextExpanded;
    if (header) {
      header->setGlyph(nextExpanded ? "chevron-down" : "chevron-right");
    }
    if (body) {
      body->setVisible(nextExpanded);
      body->setParticipatesInLayout(nextExpanded);
      body->setExcludeSubtreeFromTabOrder(!nextExpanded);
    }
  }

  SidebarSectionNodes makeSidebarSection(SidebarSectionOptions options) {
    SidebarSectionNodes result;
    result.expanded = options.expanded;
    const float scale = std::max(0.1F, options.scale);

    auto section = std::make_unique<Flex>();
    section->setDirection(FlexDirection::Vertical);
    section->setAlign(FlexAlign::Stretch);
    section->setGap(2.0F * scale);

    auto heading = std::make_unique<Button>();
    heading->setText(options.title);
    heading->setVariant(ButtonVariant::Ghost);
    heading->setContentAlign(ButtonContentAlign::Start);
    heading->setGlyph(options.expanded ? "chevron-down" : "chevron-right");
    heading->setGlyphSize((options.subsection ? 13.0F : 14.0F) * scale);
    heading->setFontSize(
        (options.subsection ? Style::fontSizeBody : Style::fontSizeBody * 1.15F) * scale
    );
    if (heading->label()) {
      heading->label()->setFontWeight(FontWeight::SemiBold);
    }
    heading->setControlHeight((options.subsection ? 28.0F : 32.0F) * scale);
    heading->setPadding(0.0F, 6.0F * scale);
    heading->setGap(6.0F * scale);
    if (!options.tabFocusKey.empty() && heading->inputArea()) {
      heading->inputArea()->setTabFocusKey(options.tabFocusKey);
    }

    auto body = std::make_unique<Flex>();
    body->setDirection(FlexDirection::Vertical);
    body->setAlign(FlexAlign::Stretch);
    body->setGap(options.rowGap * scale);
    body->setPadding(0.0F, 0.0F, 0.0F, options.rowIndent * scale);
    body->setVisible(options.expanded);
    body->setParticipatesInLayout(options.expanded);
    body->setExcludeSubtreeFromTabOrder(!options.expanded);

    Button* headingPtr = heading.get();
    Flex* bodyPtr = body.get();
    headingPtr->setOnClick([headingPtr, bodyPtr, onToggle = std::move(options.onToggle)]() {
      const bool next = !bodyPtr->visible();
      headingPtr->setGlyph(next ? "chevron-down" : "chevron-right");
      bodyPtr->setVisible(next);
      bodyPtr->setParticipatesInLayout(next);
      bodyPtr->setExcludeSubtreeFromTabOrder(!next);
      if (onToggle) {
        onToggle(next);
      }
    });
    if (options.onRightClick) {
      headingPtr->setOnRightClickWithPointer(
          [cb = std::move(options.onRightClick)](
              float sceneX,
              float sceneY,
              std::uint32_t,
              std::uint32_t
          ) { cb(sceneX, sceneY); }
      );
    }

    section->addChild(std::move(heading));
    section->addChild(std::move(body));

    result.root = std::move(section);
    result.header = headingPtr;
    result.body = bodyPtr;
    return result;
  }

  std::unique_ptr<Button> makeSidebarNavRow(SidebarNavRowOptions options) {
    const float scale = std::max(0.1F, options.scale);
    auto button = std::make_unique<Button>();
    button->setText(options.label);
    button->useNavigationRow(options.icon, options.muted);
    if (options.accentOnlySelection) {
      auto palette = Button::defaultPalette(ButtonVariant::Ghost);
      palette.selected = Button::ButtonStateColors{
          .bg = clearColorSpec(),
          .border = clearColorSpec(),
          .label = colorSpecFromRole(ColorRole::Primary),
      };
      if (options.muted) {
        const auto mutedLabel = colorSpecFromRole(ColorRole::OnSurfaceVariant);
        palette.normal.label = mutedLabel;
        palette.hover.label = mutedLabel;
        palette.pressed.label = mutedLabel;
      }
      button->setCustomPalette(palette);
    }
    if (options.submenu) {
      button->setFontSize(Style::fontSizeCaption * scale);
      button->setControlHeight(30.0F * scale);
      if (button->label()) {
        button->label()->setFontWeight(FontWeight::Normal);
      }
      if (button->glyph()) {
        button->setGlyphSize(15.0F * scale);
      }
    } else if (scale != 1.0F) {
      button->setFontSize(Style::fontSizeBody * scale);
      button->setControlHeight(Style::controlHeightSm * scale);
    }
    if (options.leadingNode) {
      button->setLeadingIcon(std::move(options.leadingNode), options.leadingWidth);
    }
    if (options.trailingNode) {
      button->addChild(std::move(options.trailingNode));
    }
    if (button->label()) {
      button->label()->setFlexGrow(1.0F);
      button->label()->setMaxLines(1);
    }
    if (!options.tabFocusKey.empty() && button->inputArea()) {
      button->inputArea()->setTabFocusKey(options.tabFocusKey);
    }
    if (!options.tooltip.empty()) {
      button->setTooltip(options.tooltip);
    }
    button->setSelected(options.selected);
    button->setEnabled(options.enabled);
    if (options.onClick) {
      button->setOnClick(std::move(options.onClick));
    }
    if (options.onMiddleClick) {
      button->setOnMiddleClick(std::move(options.onMiddleClick));
    }
    if (options.onRightClick) {
      button->setOnRightClickWithPointer(
          [cb = std::move(options.onRightClick)](
              float sceneX,
              float sceneY,
              std::uint32_t,
              std::uint32_t
          ) { cb(sceneX, sceneY); }
      );
    }
    return button;
  }

  std::unique_ptr<Flex> makeSidebarInsertionLine(float height) {
    auto line = std::make_unique<Flex>();
    line->setMinHeight(height);
    line->setMaxHeight(height);
    line->setFillWidth(true);
    line->setRadius(height * 0.5F);
    line->setVisible(false);
    line->setParticipatesInLayout(false);
    line->setFill(colorSpecFromRole(ColorRole::Primary));
    return line;
  }

} // namespace ui
