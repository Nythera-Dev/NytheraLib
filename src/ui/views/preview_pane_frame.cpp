#include "ui/views/preview_pane_frame.h"

#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/scroll_view.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <algorithm>

namespace ui {

  void stylePreviewPaneSurface(Flex& pane) {
    constexpr float kPreviewPaneSurfaceOpacity = 0.38F;
    pane.setDirection(FlexDirection::Vertical);
    pane.setAlign(FlexAlign::Stretch);
    pane.setGap(Style::spaceSm);
    pane.setPadding(0.0F, Style::spaceMd, Style::spaceMd, Style::spaceMd);
    pane.setFill(colorSpecFromRole(ColorRole::Surface, kPreviewPaneSurfaceOpacity));
    pane.setRadius(Style::radiusMd);
    pane.setClipChildren(true);
  }

  std::unique_ptr<Flex> PreviewPaneFrame::build(PreviewPaneFrameOptions options) {
    auto root = std::make_unique<Flex>();
    if (options.styleAsPane) {
      stylePreviewPaneSurface(*root);
    } else {
      root->setDirection(FlexDirection::Vertical);
      root->setAlign(FlexAlign::Stretch);
      root->setGap(Style::spaceSm);
    }
    m_root = root.get();

    auto header = std::make_unique<Flex>();
    header->setDirection(FlexDirection::Horizontal);
    header->setAlign(FlexAlign::Center);
    header->setGap(Style::spaceSm);
    if (options.headerHeight > 0.0F) {
      header->setMinHeight(options.headerHeight);
      header->setMaxHeight(options.headerHeight);
    }
    m_header = static_cast<Flex*>(root->addChild(std::move(header)));

    auto title = std::make_unique<Label>();
    title->setText(options.title);
    applyTypography(*title, TypographyRole::SectionHeading);
    title->setColor(colorSpecFromRole(ColorRole::OnSurface));
    title->setFlexGrow(1.0F);
    title->setMaxLines(1);
    m_titleLabel = static_cast<Label*>(m_header->addChild(std::move(title)));

    if (options.onClose) {
      auto closeButton = std::make_unique<Button>();
      closeButton->setVariant(ButtonVariant::Ghost);
      closeButton->setGlyph("x");
      closeButton->setGlyphSize(16.0F);
      closeButton->setControlHeight(Style::controlHeightSm);
      closeButton->setPadding(0.0F, 6.0F);
      closeButton->useForegroundHover();
      if (!options.closeTooltip.empty()) {
        closeButton->setTooltip(options.closeTooltip);
      }
      closeButton->setOnClick(std::move(options.onClose));
      m_closeButton = static_cast<Button*>(m_header->addChild(std::move(closeButton)));
    } else {
      m_closeButton = nullptr;
    }

    auto scroll = std::make_unique<ScrollView>();
    scroll->setFlexGrow(1.0F);
    scroll->setViewportPaddingH(0.0F);
    scroll->setViewportPaddingV(0.0F);
    m_scroll = static_cast<ScrollView*>(root->addChild(std::move(scroll)));
    m_body = m_scroll->content();
    m_body->setGap(options.bodyGap);
    if (options.bodyPaddingTop > 0.0F) {
      m_body->setPadding(options.bodyPaddingTop, 0.0F, 0.0F, 0.0F);
    }

    if (options.includeEmptyLabel) {
      auto empty = std::make_unique<Label>();
      empty->setFontSize(Style::fontSizeBody);
      empty->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      empty->setTextAlign(TextAlign::Center);
      empty->setVisible(false);
      empty->setParticipatesInLayout(false);
      m_empty = static_cast<Label*>(m_body->addChild(std::move(empty)));
    } else {
      m_empty = nullptr;
    }

    if (options.includeFooter) {
      auto footer = std::make_unique<Flex>();
      footer->setDirection(FlexDirection::Horizontal);
      footer->setAlign(FlexAlign::Center);
      footer->setJustify(FlexJustify::End);
      footer->setGap(Style::spaceSm);
      m_footer = static_cast<Flex*>(root->addChild(std::move(footer)));
    } else {
      m_footer = nullptr;
    }

    return root;
  }

  void PreviewPaneFrame::setTitle(std::string_view title) {
    if (m_titleLabel) {
      m_titleLabel->setText(title);
    }
  }

  void PreviewPaneFrame::setEmptyMessage(std::string_view message) {
    if (m_empty) {
      m_empty->setText(message);
    }
  }

  void PreviewPaneFrame::showEmpty(bool empty) {
    if (!m_empty) {
      return;
    }
    m_empty->setVisible(empty);
    m_empty->setParticipatesInLayout(empty);
  }

  void PreviewPaneFrame::detach() {
    m_root = nullptr;
    m_header = nullptr;
    m_titleLabel = nullptr;
    m_closeButton = nullptr;
    m_scroll = nullptr;
    m_body = nullptr;
    m_footer = nullptr;
    m_empty = nullptr;
  }

  void buildPreviewDetails(
      Flex& container,
      std::span<const PreviewDetail> details,
      float availableWidth
  ) {
    while (!container.children().empty()) {
      container.removeChild(container.children().back().get());
    }
    const float labelWidth = std::min(140.0F, std::max(72.0F, availableWidth * 0.37F));
    for (const auto& detail : details) {
      auto row = std::make_unique<Flex>();
      row->setDirection(FlexDirection::Horizontal);
      row->setAlign(FlexAlign::Start);
      row->setGap(Style::spaceSm);

      auto label = std::make_unique<Label>();
      label->setText(detail.label);
      label->setFontSize(Style::fontSizeCaption);
      label->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      label->setMinWidth(labelWidth);
      label->setMaxWidth(labelWidth);

      auto value = std::make_unique<Label>();
      value->setText(detail.value);
      value->setFontSize(Style::fontSizeCaption);
      value->setColor(colorSpecFromRole(ColorRole::OnSurface));
      value->setMaxLines(2);
      value->setEllipsize(TextEllipsize::End);
      value->setFlexGrow(1.0F);

      row->addChild(std::move(label));
      row->addChild(std::move(value));
      container.addChild(std::move(row));
    }
  }

} // namespace ui
