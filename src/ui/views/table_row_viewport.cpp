#include "ui/views/table_row_viewport.h"

namespace ui {

  TableRowViewport::TableRowViewport(float gap, float verticalPadding, float sidePadding)
      : m_verticalPadding(verticalPadding) {
    setClipChildren(true);
    setDirection(FlexDirection::Vertical);
    setAlign(FlexAlign::Stretch);

    auto strip = std::make_unique<Flex>();
    strip->setDirection(FlexDirection::Horizontal);
    strip->setAlign(FlexAlign::Center);
    strip->setParticipatesInLayout(false);
    strip->setMirrorInRtl(false);
    strip->setGap(gap);
    strip->setPadding(verticalPadding, sidePadding);
    m_strip = static_cast<Flex*>(addChild(std::move(strip)));
  }

  void TableRowViewport::configureCell(Flex& cell, float width, float textInset) {
    cell.setClipChildren(true);
    cell.setMirrorInRtl(false);
    cell.setFlexGrow(0.0F);
    cell.setMinWidth(width);
    cell.setMaxWidth(width);
    cell.setPadding(0.0F, 0.0F, 0.0F, textInset);
  }

  std::unique_ptr<Flex> TableRowViewport::makeCell(float width, float textInset) {
    auto cell = std::make_unique<Flex>();
    cell->setDirection(FlexDirection::Horizontal);
    cell->setAlign(FlexAlign::Center);
    configureCell(*cell, width, textInset);
    return cell;
  }

  void TableRowViewport::setStripMetrics(float gap, float verticalPadding, float sidePadding) {
    m_verticalPadding = verticalPadding;
    if (m_strip != nullptr) {
      m_strip->setGap(gap);
      m_strip->setPadding(verticalPadding, sidePadding);
    }
  }

  void TableRowViewport::setSidePadding(float sidePadding) {
    if (m_strip != nullptr) {
      m_strip->setPadding(m_verticalPadding, sidePadding);
    }
  }

  void TableRowViewport::applyViewport(
      Renderer& renderer,
      float contentWidth,
      float rowHeight,
      float scrollOffset
  ) {
    if (m_strip == nullptr) {
      return;
    }
    m_strip->setMirrorInRtl(false);
    m_strip->setPosition(-scrollOffset, 0.0F);
    m_strip->setSize(contentWidth, rowHeight);
    m_strip->layout(renderer);
  }

  void TableRowViewport::doLayout(Renderer& renderer) {
    Flex::doLayout(renderer);
    if (m_strip != nullptr && m_strip->visible()) {
      m_strip->layout(renderer);
    }
  }

} // namespace ui
