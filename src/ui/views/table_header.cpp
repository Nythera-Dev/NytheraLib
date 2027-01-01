#include "ui/views/table_header.h"

#include "core/input/key_modifiers.h"
#include "cursor-shape-v1-client-protocol.h"
#include "render/core/renderer.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/scrollbar.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "wayland/wayland_seat.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <linux/input-event-codes.h>
#include <ranges>
#include <unordered_set>
#include <wayland-client-protocol.h>

namespace ui {

  namespace {
    constexpr float kColumnHeaderHoverOpacity = 0.35F;
    constexpr float kResizeMarkerIdleOpacity = 0.58F;
    constexpr float kDraggedColumnBorderOpacity = 0.7F;
    constexpr float kResizeMarkerHoveredOpacity = 0.82F;
    constexpr float kColumnMarkerWidth = 2.0F;
    constexpr float kColumnMarkerHeight = 20.0F;
    constexpr float kMaxColumnWidth = 10000.0F;
    constexpr TableColumnId kFitAllSentinel = std::numeric_limits<TableColumnId>::max();
  } // namespace

  void TableColumnLayout::normalize(std::span<const TableColumnSpec> specs) {
    std::unordered_set<TableColumnId> validIds;
    for (const auto& spec : specs) {
      validIds.insert(spec.id);
    }

    std::vector<TableColumnId> cleanOrder;
    std::unordered_set<TableColumnId> seen;
    for (TableColumnId id : order) {
      if (validIds.contains(id) && seen.insert(id).second) {
        cleanOrder.push_back(id);
      }
    }
    for (const auto& spec : specs) {
      if (seen.insert(spec.id).second) {
        cleanOrder.push_back(spec.id);
      }
    }
    order = std::move(cleanOrder);

    std::unordered_set<TableColumnId> visibleSet;
    for (TableColumnId id : visible) {
      if (validIds.contains(id)) {
        visibleSet.insert(id);
      }
    }
    if (visibleSet.empty() && !order.empty()) {
      visibleSet.insert(order.front());
    }
    visible.clear();
    for (TableColumnId id : order) {
      if (visibleSet.contains(id)) {
        visible.push_back(id);
      }
    }
  }

  bool TableColumnLayout::isVisible(TableColumnId id) const {
    return std::ranges::contains(visible, id);
  }

  bool TableColumnLayout::setVisible(
      TableColumnId id,
      bool show,
      std::span<const TableColumnSpec> specs
  ) {
    if (show == isVisible(id)) {
      return false;
    }
    if (!show && visible.size() <= 1) {
      return false;
    }
    if (show) {
      visible.push_back(id);
    } else {
      std::erase(visible, id);
    }
    normalize(specs);
    return true;
  }

  bool TableColumnLayout::move(TableColumnId id, std::size_t visibleDestination) {
    const auto visIt = std::ranges::find(visible, id);
    if (visIt == visible.end() || visible.size() < 2) {
      return false;
    }
    const std::size_t clampedDest = std::min(visibleDestination, visible.size() - 1);
    std::vector<TableColumnId> others;
    others.reserve(visible.size() - 1);
    for (TableColumnId col : visible) {
      if (col != id) {
        others.push_back(col);
      }
    }
    others.insert(others.begin() + static_cast<std::ptrdiff_t>(clampedDest), id);
    if (others == visible) {
      return false;
    }
    visible = std::move(others);

    // Update full order so visible columns keep their new relative positions while hidden
    // columns stay near their neighbors.
    std::unordered_set<TableColumnId> visibleSet(visible.begin(), visible.end());
    std::vector<TableColumnId> nextOrder;
    nextOrder.reserve(order.size());
    std::size_t visIdx = 0;
    for (TableColumnId col : order) {
      if (visibleSet.contains(col)) {
        nextOrder.push_back(visible[visIdx++]);
      } else {
        nextOrder.push_back(col);
      }
    }
    order = std::move(nextOrder);
    return true;
  }

  std::vector<TableColumnId> TableColumnLayout::visibleColumns() const { return visible; }

  float computeTableContentWidth(
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& widths,
      float gap,
      float sidePadding
  ) {
    if (visibleColumns.empty()) {
      return 2.0F * sidePadding;
    }
    float total = 2.0F * sidePadding;
    for (std::size_t i = 0; i < visibleColumns.size(); ++i) {
      if (i > 0) {
        total += gap;
      }
      if (const auto it = widths.find(visibleColumns[i]); it != widths.end()) {
        total += it->second;
      }
    }
    return total;
  }

  std::unordered_map<TableColumnId, float> computeTableColumnWidths(
      std::span<const TableColumnSpec> specs,
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& preferredWidths,
      float viewportWidth,
      float gap,
      float sidePadding,
      bool allowCompression
  ) {
    std::unordered_map<TableColumnId, const TableColumnSpec*> specMap;
    for (const auto& spec : specs) {
      specMap[spec.id] = &spec;
    }

    std::unordered_map<TableColumnId, float> result;
    if (visibleColumns.empty()) {
      return result;
    }

    const float gapTotal = gap * static_cast<float>(visibleColumns.size() - 1);
    const float available = std::max(0.0F, viewportWidth - 2.0F * sidePadding - gapTotal);

    float fixedSum = 0.0F;
    float flexWeightSum = 0.0F;
    std::optional<TableColumnId> autoFillCol;

    for (TableColumnId id : visibleColumns) {
      const auto* spec = specMap.contains(id) ? specMap[id] : nullptr;
      const float minW = spec ? spec->minWidth : 32.0F;
      const auto prefIt = preferredWidths.find(id);
      const bool hasPref = prefIt != preferredWidths.end();

      if (spec && spec->autoFill && (!hasPref || prefIt->second <= 0.0F) && !autoFillCol) {
        autoFillCol = id;
        result[id] = minW;
        continue;
      }
      if (spec && spec->flexWeight > 0.0F && (!hasPref || prefIt->second <= 0.0F)) {
        if (!autoFillCol) {
          flexWeightSum += spec->flexWeight;
          result[id] = minW;
          continue;
        }
        // When an autoFill column is already active, treat sibling flexWeight columns as fixed
        // defaults so fixedSum is never under-counted.
      }
      const float raw = hasPref ? prefIt->second : (spec ? spec->defaultWidth : 120.0F);
      const float clamped = std::clamp(raw, minW, kMaxColumnWidth);
      result[id] = clamped;
      fixedSum += clamped;
    }

    if (autoFillCol) {
      const auto* spec = specMap[*autoFillCol];
      const float minW = spec ? spec->minWidth : 80.0F;
      const float remaining = available - fixedSum;
      result[*autoFillCol] = std::max(minW, remaining);
    } else if (flexWeightSum > 0.0F) {
      const float remaining = std::max(0.0F, available - fixedSum);
      for (TableColumnId id : visibleColumns) {
        const auto* spec = specMap.contains(id) ? specMap[id] : nullptr;
        const auto prefIt = preferredWidths.find(id);
        const bool hasPref = prefIt != preferredWidths.end() && prefIt->second > 0.0F;
        if (spec && spec->flexWeight > 0.0F && !hasPref) {
          const float share = remaining * (spec->flexWeight / flexWeightSum);
          result[id] = std::max(spec->minWidth, std::floor(share));
        }
      }
    } else if (
        allowCompression && fixedSum > available && available > 0.0F && visibleColumns.size() > 1
    ) {
      // Match Files' adaptive compression for the primary autoFill column when a narrow window
      // makes it fill or exceed the viewport, without snapping back ordinary overflow resizes.
      float minOtherWidth = kMaxColumnWidth;
      for (TableColumnId otherId : visibleColumns) {
        const auto* otherSpec = specMap.contains(otherId) ? specMap[otherId] : nullptr;
        if (!otherSpec || !otherSpec->autoFill) {
          minOtherWidth = std::min(minOtherWidth, otherSpec ? otherSpec->minWidth : 32.0F);
        }
      }
      for (TableColumnId id : visibleColumns) {
        const auto* spec = specMap.contains(id) ? specMap[id] : nullptr;
        if (spec && spec->autoFill && result[id] >= viewportWidth - minOtherWidth) {
          const float minAdaptive =
              std::clamp(viewportWidth * 0.35F, spec->minWidth, std::max(spec->minWidth, 180.0F));
          const float availableForCol = result[id] - (fixedSum - available);
          result[id] = std::min(result[id], std::max(minAdaptive, availableForCol));
          break;
        }
      }
    }

    return result;
  }

  TableColumnBounds computeTableColumnBounds(
      TableColumnId target,
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& widths,
      float gap,
      float scrollOffset,
      float sidePadding
  ) {
    float cursor = sidePadding - scrollOffset;
    for (TableColumnId id : visibleColumns) {
      const auto it = widths.find(id);
      const float w = it != widths.end() ? it->second : 0.0F;
      if (id == target) {
        return {.left = cursor, .right = cursor + w};
      }
      cursor += w + gap;
    }
    return {};
  }

  std::unique_ptr<Separator> makeColumnMarker(ColorSpec color) {
    auto node = std::make_unique<Separator>();
    node->setHitTestVisible(false);
    node->setOrientation(SeparatorOrientation::VerticalRule);
    node->setThickness(kColumnMarkerWidth);
    node->setGradientEdges(true);
    node->setColor(color);
    node->setSize(kColumnMarkerWidth, kColumnMarkerHeight);
    return node;
  }

  TableHeader::TableHeader(Callbacks callbacks) : m_callbacks(std::move(callbacks)) {}

  std::unique_ptr<Flex> TableHeader::buildHeader() {
    auto headerRoot = std::make_unique<Flex>();
    m_header = headerRoot.get();
    headerRoot->setVisible(m_visible);
    headerRoot->setParticipatesInLayout(m_visible);
    headerRoot->setExcludeSubtreeFromTabOrder(!m_visible);
    headerRoot->setMinHeight(kTableHeaderHeight);

    auto viewport = std::make_unique<Flex>();
    viewport->setParticipatesInLayout(false);
    viewport->setClipChildren(true);
    m_viewport = static_cast<Flex*>(headerRoot->addChild(std::move(viewport)));

    auto strip = std::make_unique<Flex>();
    strip->setParticipatesInLayout(false);
    strip->setMirrorInRtl(false);
    strip->setAlign(FlexAlign::Center);
    strip->setGap(m_gap);
    strip->setPadding(5.0F, m_sidePadding);
    m_strip = static_cast<Flex*>(m_viewport->addChild(std::move(strip)));

    auto divider = std::make_unique<Separator>();
    divider->setParticipatesInLayout(false);
    divider->setHitTestVisible(false);
    divider->setOrientation(SeparatorOrientation::HorizontalRule);
    divider->setThickness(1.0F);
    divider->setGradientEdges(false);
    divider->setColor(colorSpecFromRole(
        ColorRole::OutlineVariant,
        kTableHeaderDividerOpacity /* Subtle list header divider. */
    ));
    m_bottomDivider = static_cast<Separator*>(headerRoot->addChild(std::move(divider)));

    rebuildStrip();
    return headerRoot;
  }

  std::unique_ptr<Flex> TableHeader::buildHorizontalScrollbar() {
    auto track = std::make_unique<Flex>();
    m_horizontalTrack = track.get();
    track->setMinHeight(12.0F);
    track->setMaxHeight(12.0F);
    track->setVisible(false);
    track->setParticipatesInLayout(false);

    auto bar = std::make_unique<Scrollbar>();
    bar->setOrientation(ScrollOrientation::Horizontal);
    bar->setParticipatesInLayout(false);
    bar->setOnScrollChanged([this](float offset) { setScrollOffset(offset); });
    m_horizontalScrollbar = static_cast<Scrollbar*>(track->addChild(std::move(bar)));
    return track;
  }

  void TableHeader::detachUi() {
    cancelGesture();
    m_header = nullptr;
    m_viewport = nullptr;
    m_strip = nullptr;
    m_horizontalTrack = nullptr;
    m_horizontalScrollbar = nullptr;
    m_headers.clear();
    m_markers.clear();
    m_dropMarker = nullptr;
    m_bottomDivider = nullptr;
  }

  void TableHeader::setColumns(
      std::vector<TableColumnSpec> specs,
      TableColumnLayout layout,
      std::unordered_map<TableColumnId, float> preferredWidths
  ) {
    m_specs = std::move(specs);
    m_layout = std::move(layout);
    m_layout.normalize(m_specs);
    m_preferredWidths = std::move(preferredWidths);
    m_explicitResizeViewport = 0.0F;
    m_visibleColumns = m_layout.visibleColumns();
    m_displayWidths = computeTableColumnWidths(
        m_specs,
        m_visibleColumns,
        m_preferredWidths,
        m_viewportWidth,
        m_gap,
        m_sidePadding,
        !m_resizingColumn.has_value()
    );
    rebuildStrip();
  }

  void TableHeader::setPreferredWidths(std::unordered_map<TableColumnId, float> widths) {
    m_preferredWidths = std::move(widths);
    m_explicitResizeViewport = 0.0F;
  }

  void TableHeader::setColumnLayout(TableColumnLayout layout) {
    m_layout = std::move(layout);
    m_layout.normalize(m_specs);
    m_visibleColumns = m_layout.visibleColumns();
    rebuildStrip();
  }

  void TableHeader::setColumnTextInset(TableColumnId id, float inset) {
    for (auto& spec : m_specs) {
      if (spec.id == id) {
        spec.textInset = inset;
        break;
      }
    }
    if (const auto it = m_headers.find(id); it != m_headers.end() && it->second != nullptr) {
      it->second->setPadding(0.0F, 0.0F, 0.0F, inset);
    }
  }

  void TableHeader::applyDefaultColumnTextInsets(
      std::optional<TableColumnId> primaryColumn,
      float primaryInset
  ) {
    if (m_visibleColumns.empty()) {
      return;
    }
    const TableColumnId primary = primaryColumn.value_or(m_visibleColumns.front());
    const TableColumnId trailing = m_visibleColumns.back();
    for (TableColumnId id : m_visibleColumns) {
      const float inset =
          (id == primary) ? primaryInset : tableColumnTextInset(id == trailing, m_gap);
      setColumnTextInset(id, inset);
    }
  }

  float TableHeader::columnTextInset(TableColumnId id) const {
    const auto* spec = findSpec(id);
    return spec ? spec->textInset : 0.0F;
  }

  void TableHeader::setSort(std::optional<TableColumnId> column, TableSortOrder order) {
    m_sortColumn = column;
    m_sortOrder = order;
    updateHeaderLabels();
  }

  void TableHeader::setSidePadding(float padding) {
    m_sidePadding = std::max(0.0F, padding);
    if (m_strip) {
      m_strip->setPadding(5.0F, m_sidePadding);
    }
  }

  void TableHeader::setGap(float gap) {
    m_gap = std::max(0.0F, gap);
    if (m_strip) {
      m_strip->setGap(m_gap);
    }
  }

  void TableHeader::setVisible(bool visible) {
    m_visible = visible;
    if (!m_header) {
      return;
    }
    m_header->setVisible(visible);
    m_header->setParticipatesInLayout(visible);
    m_header->setExcludeSubtreeFromTabOrder(!visible);
    if (!visible) {
      cancelGesture();
    }
  }

  void TableHeader::rebuildStrip() {
    if (!m_strip) {
      return;
    }
    while (!m_strip->children().empty()) {
      m_strip->removeChild(m_strip->children().back().get());
    }
    m_headers.clear();
    m_markers.clear();
    m_dropMarker = nullptr;

    const auto styleHeader = [](Button& button, bool sortable) {
      auto headerPalette = Button::defaultPalette(ButtonVariant::Ghost);
      headerPalette.normal =
          {clearColorSpec(), clearColorSpec(), colorSpecFromRole(ColorRole::OnSurfaceVariant)};
      if (sortable) {
        headerPalette.hover = {
            colorSpecFromRole(ColorRole::Hover, kColumnHeaderHoverOpacity),
            clearColorSpec(),
            colorSpecFromRole(ColorRole::OnSurface)
        };
      } else {
        headerPalette.hover = headerPalette.normal;
      }
      headerPalette.pressed = headerPalette.hover;
      headerPalette.selected = Button::ButtonStateColors{
          clearColorSpec(),
          clearColorSpec(),
          colorSpecFromRole(ColorRole::Primary)
      };
      button.setCustomPalette(headerPalette);
      button.setFontSize(Style::fontSizeCaption);
      button.setControlHeight(26.0F);
      button.setPadding(0.0F);
      button.setContentAlign(ButtonContentAlign::Start);
      button.setMirrorInRtl(false);
    };

    for (TableColumnId id : m_visibleColumns) {
      const auto* spec = findSpec(id);
      if (!spec) {
        continue;
      }
      auto button = std::make_unique<Button>();
      button->setText(spec->label);
      button->setVariant(ButtonVariant::Ghost);
      button->setClipChildren(true);
      if (button->label()) {
        button->label()->setFlexGrow(1.0F);
        button->label()->setMaxLines(1);
      }
      styleHeader(*button, spec->sortable);
      if (spec->sortable) {
        button->setOnClick([this, id] {
          if (m_callbacks.onSortRequested) {
            m_callbacks.onSortRequested(id);
          }
        });
      }
      const float w = m_displayWidths.contains(id) ? m_displayWidths[id] : spec->minWidth;
      button->setMinWidth(w);
      button->setMaxWidth(w);
      button->setPadding(0.0F, 0.0F, 0.0F, spec->textInset);
      m_headers[id] = static_cast<Button*>(m_strip->addChild(std::move(button)));

      if (spec->resizable) {
        auto marker =
            makeColumnMarker(colorSpecFromRole(ColorRole::Primary, kResizeMarkerIdleOpacity));
        marker->setParticipatesInLayout(false);
        m_markers[id] = static_cast<Separator*>(m_strip->addChild(std::move(marker)));
      }
    }

    auto dropMarker = makeColumnMarker(colorSpecFromRole(ColorRole::Primary));
    dropMarker->setParticipatesInLayout(false);
    dropMarker->setVisible(false);
    dropMarker->setZIndex(2);
    m_dropMarker = static_cast<Separator*>(m_strip->addChild(std::move(dropMarker)));

    updateHeaderLabels();
  }

  void TableHeader::updateHeaderLabels() {
    for (TableColumnId id : m_visibleColumns) {
      const auto* spec = findSpec(id);
      const auto it = m_headers.find(id);
      if (!spec || it == m_headers.end() || !it->second) {
        continue;
      }
      const bool active = m_sortColumn.has_value() && *m_sortColumn == id;
      std::string text = spec->label;
      if (active) {
        text += (m_sortOrder == TableSortOrder::Ascending) ? "  ↑" : "  ↓";
      }
      it->second->setText(text);
      it->second->setSelected(active);
    }
  }

  const TableColumnSpec* TableHeader::findSpec(TableColumnId id) const {
    for (const auto& spec : m_specs) {
      if (spec.id == id) {
        return &spec;
      }
    }
    return nullptr;
  }

  float TableHeader::clampColumnWidth(TableColumnId id, float width) const {
    const auto* spec = findSpec(id);
    const float minW = spec ? spec->minWidth : 32.0F;
    return std::clamp(width, minW, kMaxColumnWidth);
  }

  float TableHeader::stripOrigin() const {
    float x = 0.0F;
    float y = 0.0F;
    if (m_header) {
      Node::absolutePosition(m_header, x, y);
    }
    return x + std::max(0.0F, m_leftGutter);
  }

  float TableHeader::contentWidth() const {
    return computeTableContentWidth(m_visibleColumns, m_displayWidths, m_gap, m_sidePadding);
  }

  bool TableHeader::applyColumnWidths(float viewportWidth, float leftGutter) {
    if (!m_header || !m_visible || m_visibleColumns.empty()) {
      return false;
    }
    const bool viewportChanged = m_leftGutter != leftGutter || m_viewportWidth != viewportWidth;
    m_leftGutter = leftGutter;
    m_viewportWidth = viewportWidth;

    const auto& sourceWidths = m_resizingColumn ? m_resizeWidths : m_preferredWidths;
    const bool allowCompression = !m_resizingColumn.has_value()
        && (m_explicitResizeViewport <= 0.0F || viewportWidth < m_explicitResizeViewport - 0.5F);
    auto widths = computeTableColumnWidths(
        m_specs,
        m_visibleColumns,
        sourceWidths,
        viewportWidth,
        m_gap,
        m_sidePadding,
        allowCompression
    );
    const bool changed = widths != m_displayWidths;
    m_displayWidths = std::move(widths);

    if (!gestureActive()) {
      m_scrollOffset = std::min(m_scrollOffset, std::max(0.0F, contentWidth() - viewportWidth));
    }
    const bool overflow = contentWidth() > viewportWidth + 0.5F;
    const bool scrollbarChanged = m_horizontalTrack && m_horizontalTrack->visible() != overflow;
    if (scrollbarChanged) {
      m_horizontalTrack->setVisible(overflow);
      m_horizontalTrack->setParticipatesInLayout(overflow);
    }
    for (TableColumnId id : m_visibleColumns) {
      const auto it = m_headers.find(id);
      if (it == m_headers.end() || !it->second) {
        continue;
      }
      const float w = m_displayWidths[id];
      it->second->setMinWidth(w);
      it->second->setMaxWidth(w);
      if (const auto* spec = findSpec(id)) {
        it->second->setPadding(0.0F, 0.0F, 0.0F, spec->textInset);
      }
    }
    if (changed && m_callbacks.onDisplayWidthsChanged) {
      m_callbacks.onDisplayWidthsChanged(m_displayWidths);
    }
    return changed || viewportChanged || scrollbarChanged;
  }

  void TableHeader::arrangeAfterWidthChange(Renderer& renderer) {
    if (!m_header || !m_visible || !m_viewport || !m_strip) {
      return;
    }
    m_viewport->setSize(m_viewportWidth, m_header->height());
    m_viewport->setPosition(std::max(0.0F, m_leftGutter), 0.0F);
    const float width = std::max(m_viewportWidth, contentWidth());
    if (m_strip->x() != -m_scrollOffset && m_callbacks.onViewportScrollChanged) {
      m_callbacks.onViewportScrollChanged(width, m_scrollOffset);
    }
    m_strip->setSize(width, m_header->height());
    m_strip->setPosition(-m_scrollOffset, 0.0F);
    m_strip->layout(renderer);
    if (m_horizontalTrack && m_horizontalTrack->visible() && m_horizontalScrollbar) {
      m_horizontalScrollbar->setPosition(std::max(0.0F, m_leftGutter), 0.0F);
      m_horizontalScrollbar->setSize(m_viewportWidth, m_horizontalTrack->height());
      m_horizontalScrollbar->update(m_viewportWidth, contentWidth(), m_scrollOffset);
      m_horizontalScrollbar->layout(renderer);
    }
    if (m_bottomDivider) {
      m_bottomDivider->setPosition(0.0F, std::max(0.0F, m_header->height() - 1.0F));
      m_bottomDivider->setSize(m_header->width(), 1.0F);
      m_bottomDivider->layout(renderer);
    }
  }

  void TableHeader::positionColumnMarkers() {
    if (!m_header || !m_visible) {
      return;
    }
    for (TableColumnId id : m_visibleColumns) {
      const auto it = m_markers.find(id);
      if (it == m_markers.end() || !it->second) {
        continue;
      }
      const auto bounds = computeTableColumnBounds(
          id,
          m_visibleColumns,
          m_displayWidths,
          m_gap,
          0.0F,
          m_sidePadding
      );
      const float edge = bounds.right + (id == m_visibleColumns.back() ? 0.0F : m_gap * 0.5F);
      it->second->setPosition(
          edge - kColumnMarkerWidth * 0.5F,
          (m_header->height() - kColumnMarkerHeight) * 0.5F
      );
    }
  }

  void TableHeader::layoutVisibleMarkers(Renderer& renderer) {
    if (!m_header || !m_visible) {
      return;
    }
    for (const auto& [id, marker] : m_markers) {
      if (marker && marker->visible()) {
        marker->layout(renderer);
      }
    }
    if (m_dropMarker && m_dropMarker->visible()) {
      m_dropMarker->layout(renderer);
    }
  }

  bool TableHeader::syncLayout(
      Renderer& renderer,
      float viewportWidth,
      float leftGutter,
      const std::function<void()>& onRelayout
  ) {
    if (!m_header || !m_visible || m_visibleColumns.empty()) {
      return false;
    }
    applyPendingFit(renderer);
    const bool changed = applyColumnWidths(viewportWidth, leftGutter);
    if (changed && onRelayout) {
      onRelayout();
    }
    arrangeAfterWidthChange(renderer);
    positionColumnMarkers();
    layoutVisibleMarkers(renderer);
    return changed;
  }

  std::unordered_map<TableColumnId, float> TableHeader::previewWidths() const {
    auto widths = m_preferredWidths;
    if (m_resizingColumn && !m_dividerPress) {
      const TableColumnId col = *m_resizingColumn;
      const auto dispIt = m_displayWidths.find(col);
      const auto startIt = m_resizeStartWidths.find(col);
      if (dispIt != m_displayWidths.end()
          && startIt != m_resizeStartWidths.end()
          && dispIt->second != startIt->second) {
        widths[col] = dispIt->second;
      }
    }
    return widths;
  }

  void TableHeader::requestFit(std::optional<TableColumnId> column) {
    if (!m_visible) {
      return;
    }
    m_pendingFit =
        column ? std::vector<TableColumnId>{*column} : std::vector<TableColumnId>{kFitAllSentinel};
    if (m_callbacks.onRequestLayout) {
      m_callbacks.onRequestLayout();
    }
  }

  void TableHeader::applyPendingFit(Renderer& renderer) {
    if (m_pendingFit.empty() || !m_visible || !m_callbacks.onMeasureColumn) {
      return;
    }
    const auto columns = std::exchange(m_pendingFit, {});
    const bool fitAll = columns.size() == 1 && columns.front() == kFitAllSentinel;
    if (!fitAll) {
      for (TableColumnId id : columns) {
        if (!std::ranges::contains(m_visibleColumns, id)) {
          continue;
        }
        const auto* spec = findSpec(id);
        if (!spec) {
          continue;
        }
        const std::string heading = spec->label + "  ↑";
        const float headerWidth = renderer.measureText(heading, Style::fontSizeCaption).width;
        const float measured = m_callbacks.onMeasureColumn(renderer, id);
        const float width = std::max(headerWidth, measured) + spec->textInset + m_gap;
        m_preferredWidths[id] = clampColumnWidth(id, std::ceil(width));
      }
      m_explicitResizeViewport = m_viewportWidth;
      if (m_callbacks.onPreferredWidthsChanged) {
        m_callbacks.onPreferredWidthsChanged(m_preferredWidths);
      }
      return;
    }

    struct FitEntry {
      TableColumnId id = 0;
      float ideal = 0.0F;
      float minWidth = 0.0F;
      float assigned = 0.0F;
    };
    std::vector<FitEntry> entries;
    entries.reserve(m_visibleColumns.size());
    float totalIdeal = 0.0F;
    float totalMin = 0.0F;
    for (TableColumnId id : m_visibleColumns) {
      const auto* spec = findSpec(id);
      if (!spec) {
        continue;
      }
      const std::string heading = spec->label + "  ↑";
      const float headerWidth = renderer.measureText(heading, Style::fontSizeCaption).width;
      const float measured = m_callbacks.onMeasureColumn(renderer, id);
      const float ideal = clampColumnWidth(
          id,
          std::ceil(std::max(headerWidth, measured) + spec->textInset + m_gap)
      );
      entries.push_back({id, ideal, spec->minWidth, ideal});
      totalIdeal += ideal;
      totalMin += spec->minWidth;
    }
    const float gapTotal = m_gap * static_cast<float>(entries.size() > 1 ? entries.size() - 1 : 0);
    const float available = std::max(0.0F, m_viewportWidth - 2.0F * m_sidePadding - gapTotal);
    if (available > 0.0F && totalIdeal > available) {
      if (totalMin >= available) {
        for (auto& entry : entries) {
          entry.assigned = entry.minWidth;
        }
      } else {
        const float scale = (available - totalMin) / (totalIdeal - totalMin);
        float used = 0.0F;
        for (auto& entry : entries) {
          entry.assigned = entry.minWidth + std::floor((entry.ideal - entry.minWidth) * scale);
          used += entry.assigned;
        }
        int remainder = static_cast<int>(std::floor(available - used));
        while (remainder > 0) {
          bool grew = false;
          for (auto& entry : entries) {
            if (remainder <= 0) {
              break;
            }
            if (entry.assigned + 1.0F <= entry.ideal) {
              entry.assigned += 1.0F;
              --remainder;
              grew = true;
            }
          }
          if (!grew) {
            break;
          }
        }
      }
    }
    for (const auto& entry : entries) {
      m_preferredWidths[entry.id] = entry.assigned;
    }
    m_explicitResizeViewport = 0.0F;
    if (m_callbacks.onPreferredWidthsChanged) {
      m_callbacks.onPreferredWidthsChanged(m_preferredWidths);
    }
  }

  void TableHeader::cancelGesture() {
    const auto resize = m_resizingColumn;
    m_dividerPress.reset();
    m_resizingColumn.reset();
    m_resizeWidths.clear();
    if (resize && m_markers.contains(*resize) && m_markers[*resize]) {
      m_markers[*resize]->setColor(colorSpecFromRole(ColorRole::Primary, kResizeMarkerIdleOpacity));
    }
    if (m_hoverBoundary && m_markers.contains(*m_hoverBoundary) && m_markers[*m_hoverBoundary]) {
      m_markers[*m_hoverBoundary]->setColor(
          colorSpecFromRole(ColorRole::Primary, kResizeMarkerIdleOpacity)
      );
    }
    m_hoverBoundary.reset();
    if (m_columnDrag) {
      if (m_headers.contains(m_columnDrag->column) && m_headers[m_columnDrag->column]) {
        m_headers[m_columnDrag->column]->setBorder(clearColorSpec(), 0.0F);
      }
      if (m_dropMarker) {
        m_dropMarker->setVisible(false);
      }
      m_columnDrag.reset();
    }
    if (resize) {
      applyColumnWidths(m_viewportWidth, m_leftGutter);
    }
    if (m_callbacks.onRequestLayout) {
      m_callbacks.onRequestLayout();
    }
  }

  bool TableHeader::headerAt(float x, float y) const {
    return m_header && m_visible && m_header->containsScenePoint(x, y);
  }

  std::optional<TableColumnId> TableHeader::columnAt(float x) const {
    const float local = x - stripOrigin();
    if (!m_visible || local < 0.0F || local >= m_viewportWidth) {
      return std::nullopt;
    }
    for (TableColumnId id : m_visibleColumns) {
      const auto bounds = computeTableColumnBounds(
          id,
          m_visibleColumns,
          m_displayWidths,
          m_gap,
          m_scrollOffset,
          m_sidePadding
      );
      if (local >= bounds.left && local < bounds.right) {
        return id;
      }
    }
    return std::nullopt;
  }

  TableColumnBounds TableHeader::columnBounds(TableColumnId id, bool includeScroll) const {
    return computeTableColumnBounds(
        id,
        m_visibleColumns,
        m_displayWidths,
        m_gap,
        includeScroll ? m_scrollOffset : 0.0F,
        m_sidePadding
    );
  }

  void TableHeader::setScrollOffset(float offset) {
    offset = std::clamp(offset, 0.0F, std::max(0.0F, contentWidth() - m_viewportWidth));
    if (offset == m_scrollOffset || gestureActive()) {
      return;
    }
    m_scrollOffset = offset;
    m_dividerClick.reset();
    if (m_callbacks.onRequestLayout) {
      m_callbacks.onRequestLayout();
    }
  }

  bool TableHeader::scrollHorizontally(float delta) {
    if (!m_visible || contentWidth() <= m_viewportWidth) {
      return false;
    }
    setScrollOffset(m_scrollOffset + delta);
    return true;
  }

  void TableHeader::revealColumn(TableColumnId id) {
    if (!m_visible || !std::ranges::contains(m_visibleColumns, id)) {
      return;
    }
    const auto bounds = computeTableColumnBounds(
        id,
        m_visibleColumns,
        m_displayWidths,
        m_gap,
        m_scrollOffset,
        m_sidePadding
    );
    if (bounds.left < 0.0F || bounds.right > m_viewportWidth) {
      setScrollOffset(m_scrollOffset + bounds.left - m_sidePadding);
    }
  }

  bool
  TableHeader::handlePointer(const PointerEvent& event, float x, float y, std::uint32_t modifiers) {
    if (!m_visible
        || !m_header
        || m_visibleColumns.empty()
        || (m_callbacks.canHandlePointer && !m_callbacks.canHandlePointer())) {
      return false;
    }

    if (event.type == PointerEvent::Type::Axis
        && (event.axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL
            || (event.axis == WL_POINTER_AXIS_VERTICAL_SCROLL
                && (modifiers & KeyMod::Shift) != 0U))) {
      const bool overBody = m_callbacks.containsBodyPoint && m_callbacks.containsBodyPoint(x, y);
      if (headerAt(x, y) || overBody) {
        const InputArea::PointerData scroll{
            .axis = event.axis,
            .axisSource = event.axisSource,
            .axisValue = event.axisValue,
            .axisDiscrete = event.axisDiscrete,
            .axisValue120 = event.axisValue120,
            .axisLines = event.axisLines,
        };
        if (scrollHorizontally(scroll.scrollDelta(32.0F))) {
          return true;
        }
      }
      return false;
    }

    const bool leftButton = event.type == PointerEvent::Type::Button && event.button == BTN_LEFT;
    const bool motion = event.type == PointerEvent::Type::Motion;
    const bool leave = event.type == PointerEvent::Type::Leave;
    float hx = 0.0F;
    float hy = 0.0F;
    Node::absolutePosition(m_header, hx, hy);
    const float origin = stripOrigin();
    const float columnX = x - origin + m_scrollOffset;
    const bool inHeader = !leave
        && x >= origin
        && x < origin + m_viewportWidth
        && y >= hy
        && y < hy + m_header->height();
    const bool inHeaderArea =
        !leave && x >= hx && x < hx + m_header->width() && y >= hy && y < hy + m_header->height();

    if (m_resizingColumn) {
      const TableColumnId column = *m_resizingColumn;
      if (leave) {
        m_dividerPress.reset();
        cancelGesture();
        return true;
      }
      if (m_callbacks.onSetCursorShape) {
        m_callbacks.onSetCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE);
      }
      if (motion) {
        if (std::abs(x - m_dragX) > 2.0F) {
          m_dividerPress.reset();
        }
        const float startW =
            m_resizeStartWidths.contains(column) ? m_resizeStartWidths[column] : 0.0F;
        m_resizeWidths[column] = clampColumnWidth(column, startW + x - m_dragX);
        applyColumnWidths(m_viewportWidth, m_leftGutter);
        if (m_callbacks.onRequestLayout) {
          m_callbacks.onRequestLayout();
        }
        return true;
      }
      if (leftButton && !event.pressed) {
        if (m_dividerPress) {
          m_dividerClick = *m_dividerPress;
        }
        const auto nextPreferred = previewWidths();
        const bool changed = nextPreferred != m_preferredWidths;
        m_preferredWidths = nextPreferred;
        if (changed) {
          m_explicitResizeViewport = m_viewportWidth;
        }
        cancelGesture();
        if (m_callbacks.onCancelPointerCapture) {
          m_callbacks.onCancelPointerCapture();
        }
        if (changed && m_callbacks.onPreferredWidthsChanged) {
          m_callbacks.onPreferredWidthsChanged(m_preferredWidths);
        }
        return true;
      }
      return true;
    }

    if (m_columnDrag) {
      auto& drag = *m_columnDrag;
      if (leave) {
        if (m_callbacks.onCancelPointerCapture) {
          m_callbacks.onCancelPointerCapture();
        }
        cancelGesture();
        return false;
      }
      if (leftButton && !event.pressed) {
        const TableColumnId column = drag.column;
        const auto destination = drag.destination;
        cancelGesture();
        if (!destination) {
          return false; // Normal click proceeds to Button::onClick (sort).
        }
        if (inHeader && m_layout.move(column, *destination)) {
          m_visibleColumns = m_layout.visibleColumns();
          rebuildStrip();
          applyColumnWidths(m_viewportWidth, m_leftGutter);
          if (m_callbacks.onLayoutChanged) {
            m_callbacks.onLayoutChanged(m_layout);
          }
        }
        return true; // Drag never triggers sort.
      }
      if (motion
          && (drag.destination || std::hypot(x - drag.x, y - drag.y) > Style::dragStartThreshold)) {
        if (!drag.destination) {
          if (m_callbacks.onCancelPointerCapture) {
            m_callbacks.onCancelPointerCapture();
          }
          if (m_callbacks.onPointerLeave) {
            m_callbacks.onPointerLeave();
          }
          if (m_headers.contains(drag.column) && m_headers[drag.column]) {
            m_headers[drag.column]->setBorder(
                colorSpecFromRole(ColorRole::Primary, kDraggedColumnBorderOpacity),
                1.0F
            );
          }
        }

        float edge = columnX;
        std::size_t destination = 0;
        for (TableColumnId col : m_visibleColumns) {
          if (col == drag.column) {
            continue;
          }
          const auto bounds = computeTableColumnBounds(
              col,
              m_visibleColumns,
              m_displayWidths,
              m_gap,
              0.0F,
              m_sidePadding
          );
          if (columnX < (bounds.left + bounds.right) * 0.5F) {
            edge = bounds.left - m_gap * 0.5F;
            break;
          }
          edge = bounds.right + m_gap * 0.5F;
          ++destination;
        }
        drag.destination = destination;
        if (m_dropMarker) {
          m_dropMarker->setVisible(inHeader);
          m_dropMarker->setPosition(edge - 1.0F, (m_header->height() - 20.0F) * 0.5F);
        }
        if (m_callbacks.onSetCursorShape) {
          m_callbacks.onSetCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRABBING);
        }
        if (m_callbacks.onRequestLayout) {
          m_callbacks.onRequestLayout();
        }
        return true;
      }
      return false;
    }

    std::optional<TableColumnId> boundary;
    if (inHeader) {
      for (TableColumnId id : m_visibleColumns) {
        const auto* spec = findSpec(id);
        if (!spec || !spec->resizable) {
          continue;
        }
        const auto bounds = computeTableColumnBounds(
            id,
            m_visibleColumns,
            m_displayWidths,
            m_gap,
            0.0F,
            m_sidePadding
        );
        const float edge = bounds.right + (id == m_visibleColumns.back() ? 0.0F : m_gap * 0.5F);
        if (std::abs(columnX - edge) <= 6.0F) {
          boundary = id;
          break;
        }
      }
    }

    if (inHeaderArea
        && event.type == PointerEvent::Type::Button
        && event.button == BTN_RIGHT
        && event.pressed) {
      if (m_callbacks.onHeaderContextMenu) {
        m_callbacks.onHeaderContextMenu(boundary ? boundary : columnAt(x), x, y);
      }
      return true;
    }

    if ((motion || leave || event.type == PointerEvent::Type::Enter)
        && m_hoverBoundary != boundary) {
      if (m_hoverBoundary && m_markers.contains(*m_hoverBoundary) && m_markers[*m_hoverBoundary]) {
        m_markers[*m_hoverBoundary]->setColor(
            colorSpecFromRole(ColorRole::Primary, kResizeMarkerIdleOpacity)
        );
      }
      m_hoverBoundary = boundary;
      if (boundary && m_markers.contains(*boundary) && m_markers[*boundary]) {
        m_markers[*boundary]->setColor(
            colorSpecFromRole(ColorRole::Primary, kResizeMarkerHoveredOpacity)
        );
      }
      if (m_callbacks.onRequestRedraw) {
        m_callbacks.onRequestRedraw();
      }
    }

    if (boundary && leftButton && event.pressed) {
      if (m_callbacks.onCancelPointerCapture) {
        m_callbacks.onCancelPointerCapture();
      }
      if (m_dividerClick
          && m_dividerClick->column == *boundary
          && event.time - m_dividerClick->time <= 500U
          && std::abs(x - m_dividerClick->x) <= 6.0F) {
        requestFit(boundary);
        m_dividerClick.reset();
        return true;
      }
      m_dividerClick.reset();
      m_dividerPress = DividerClick{*boundary, event.time, x};
      m_resizingColumn = boundary;
      m_dragX = x;
      m_resizeStartWidths = m_displayWidths;
      m_resizeWidths.clear();
      for (TableColumnId id : m_visibleColumns) {
        const auto* spec = findSpec(id);
        const auto prefIt = m_preferredWidths.find(id);
        const bool hasPref = prefIt != m_preferredWidths.end() && prefIt->second > 0.0F;
        if (spec && spec->autoFill && !hasPref) {
          continue;
        }
        if (const auto dispIt = m_displayWidths.find(id); dispIt != m_displayWidths.end()) {
          m_resizeWidths[id] = dispIt->second;
        }
      }
      if (m_markers.contains(*boundary) && m_markers[*boundary]) {
        m_markers[*boundary]->setColor(colorSpecFromRole(ColorRole::Primary));
      }
      return true;
    }

    if (boundary && (motion || event.type == PointerEvent::Type::Enter)) {
      if (m_callbacks.onPointerLeave) {
        m_callbacks.onPointerLeave();
      }
      if (m_callbacks.onSetCursorShape) {
        m_callbacks.onSetCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE);
      }
      return true;
    }

    if (leftButton && event.pressed) {
      m_dividerClick.reset();
      if (inHeader) {
        if (const auto col = columnAt(x)) {
          if (const auto* spec = findSpec(*col); spec && spec->reorderable) {
            m_columnDrag = ColumnDrag{*col, x, y, std::nullopt};
          }
        }
      }
    }

    return false;
  }

} // namespace ui
