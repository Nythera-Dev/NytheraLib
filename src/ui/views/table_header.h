#pragma once

#include "ui/palette.h"
#include "ui/style.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

class Button;
class Flex;
class Renderer;
class Scrollbar;
class Separator;
struct PointerEvent;

namespace ui {

  inline constexpr float kTableHeaderHeight = 36.0F;
  inline constexpr float kTableHeaderDividerOpacity = 0.45F;

  [[nodiscard]] constexpr float
  tableColumnTextInset(bool trailing, float gap = Style::spaceSm) noexcept {
    return trailing ? 12.0F : 12.0F - gap * 0.5F;
  }

  using TableColumnId = std::uint32_t;

  enum class TableSortOrder : std::uint8_t { Ascending, Descending };

  struct TableColumnSpec {
    TableColumnId id = 0;
    std::string label;
    float minWidth = 32.0F;
    float defaultWidth = 120.0F;
    // When > 0 and no explicit resized width is set, distributes remaining viewport width
    // proportionally among flex columns.
    float flexWeight = 0.0F;
    // When true (e.g. primary Name column), width=0 auto-fills remaining viewport and compresses
    // gracefully when other columns overflow.
    bool autoFill = false;
    bool sortable = true;
    bool resizable = true;
    bool reorderable = true;
    float textInset = 0.0F;
  };

  struct TableColumnBounds {
    float left = 0.0F;
    float right = 0.0F;
    [[nodiscard]] float width() const noexcept { return right - left; }
  };

  struct TableColumnLayout {
    std::vector<TableColumnId> order;
    std::vector<TableColumnId> visible;

    void normalize(std::span<const TableColumnSpec> specs);
    [[nodiscard]] bool isVisible(TableColumnId id) const;
    bool setVisible(TableColumnId id, bool show, std::span<const TableColumnSpec> specs);
    bool move(TableColumnId id, std::size_t visibleDestination);
    [[nodiscard]] std::vector<TableColumnId> visibleColumns() const;
  };

  [[nodiscard]] float computeTableContentWidth(
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& widths,
      float gap = Style::spaceSm,
      float sidePadding = Style::spaceSm
  );

  [[nodiscard]] std::unordered_map<TableColumnId, float> computeTableColumnWidths(
      std::span<const TableColumnSpec> specs,
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& preferredWidths,
      float viewportWidth,
      float gap = Style::spaceSm,
      float sidePadding = Style::spaceSm,
      bool allowCompression = true
  );

  [[nodiscard]] TableColumnBounds computeTableColumnBounds(
      TableColumnId target,
      std::span<const TableColumnId> visibleColumns,
      const std::unordered_map<TableColumnId, float>& widths,
      float gap = Style::spaceSm,
      float scrollOffset = 0.0F,
      float sidePadding = Style::spaceSm
  );

  [[nodiscard]] std::unique_ptr<Separator> makeColumnMarker(ColorSpec color);

  class TableHeader {
  public:
    struct Callbacks {
      std::function<void(TableColumnId)> onSortRequested;
      std::function<void(const std::unordered_map<TableColumnId, float>&)> onPreferredWidthsChanged;
      std::function<void(const std::unordered_map<TableColumnId, float>&)> onDisplayWidthsChanged;
      std::function<void(const TableColumnLayout&)> onLayoutChanged;
      std::function<void(std::optional<TableColumnId>, float sceneX, float sceneY)>
          onHeaderContextMenu;
      std::function<float(Renderer&, TableColumnId)> onMeasureColumn;
      std::function<void(float width, float scrollOffset)> onViewportScrollChanged;
      std::function<void()> onRequestLayout;
      std::function<void()> onRequestRedraw;
      std::function<bool()> canHandlePointer;
      std::function<void(std::uint32_t shape)> onSetCursorShape;
      std::function<void()> onCancelPointerCapture;
      std::function<void()> onPointerLeave;
      std::function<bool(float sceneX, float sceneY)> containsBodyPoint;
    };

    explicit TableHeader(Callbacks callbacks = {});

    [[nodiscard]] std::unique_ptr<Flex> buildHeader();
    [[nodiscard]] std::unique_ptr<Flex> buildHorizontalScrollbar();
    void detachUi();

    void setColumns(
        std::vector<TableColumnSpec> specs,
        TableColumnLayout layout,
        std::unordered_map<TableColumnId, float> preferredWidths = {}
    );
    void setPreferredWidths(std::unordered_map<TableColumnId, float> widths);
    void setColumnLayout(TableColumnLayout layout);
    void setColumnTextInset(TableColumnId id, float inset);
    void applyDefaultColumnTextInsets(
        std::optional<TableColumnId> primaryColumn = std::nullopt,
        float primaryInset = 0.0F
    );
    [[nodiscard]] float columnTextInset(TableColumnId id) const;
    void setSort(std::optional<TableColumnId> column, TableSortOrder order);
    void setSidePadding(float padding);
    void setGap(float gap);
    void setVisible(bool visible);

    bool applyColumnWidths(float viewportWidth, float leftGutter = 0.0F);
    void arrangeAfterWidthChange(Renderer& renderer);
    void positionColumnMarkers();
    void layoutVisibleMarkers(Renderer& renderer);
    bool syncLayout(
        Renderer& renderer,
        float viewportWidth,
        float leftGutter = 0.0F,
        const std::function<void()>& onRelayout = {}
    );

    void requestFit(std::optional<TableColumnId> column = std::nullopt);
    void applyPendingFit(Renderer& renderer);

    void cancelGesture();
    bool handlePointer(const PointerEvent& event, float x, float y, std::uint32_t modifiers = 0);
    bool scrollHorizontally(float delta);
    void setScrollOffset(float offset);
    void revealColumn(TableColumnId id);

    [[nodiscard]] bool headerAt(float x, float y) const;
    [[nodiscard]] std::optional<TableColumnId> columnAt(float x) const;
    [[nodiscard]] TableColumnBounds
    columnBounds(TableColumnId id, bool includeScroll = false) const;
    [[nodiscard]] float contentWidth() const;
    [[nodiscard]] float scrollOffset() const noexcept { return m_scrollOffset; }
    [[nodiscard]] float viewportWidth() const noexcept { return m_viewportWidth; }
    [[nodiscard]] float sidePadding() const noexcept { return m_sidePadding; }
    [[nodiscard]] float gap() const noexcept { return m_gap; }
    [[nodiscard]] bool gestureActive() const noexcept {
      return m_resizingColumn.has_value() || m_columnDrag.has_value();
    }
    [[nodiscard]] bool resizing() const noexcept { return m_resizingColumn.has_value(); }
    [[nodiscard]] std::optional<TableColumnId> sortColumn() const noexcept { return m_sortColumn; }
    [[nodiscard]] TableSortOrder sortOrder() const noexcept { return m_sortOrder; }
    [[nodiscard]] const std::vector<TableColumnId>& visibleColumns() const noexcept {
      return m_visibleColumns;
    }
    [[nodiscard]] const TableColumnLayout& columnLayout() const noexcept { return m_layout; }
    [[nodiscard]] const std::unordered_map<TableColumnId, float>& preferredWidths() const noexcept {
      return m_preferredWidths;
    }
    [[nodiscard]] const std::unordered_map<TableColumnId, float>& displayWidths() const noexcept {
      return m_displayWidths;
    }
    [[nodiscard]] std::unordered_map<TableColumnId, float> previewWidths() const;
    [[nodiscard]] Flex* headerNode() const noexcept { return m_header; }
    [[nodiscard]] Flex* horizontalTrack() const noexcept { return m_horizontalTrack; }

  private:
    struct ColumnDrag {
      TableColumnId column = 0;
      float x = 0.0F;
      float y = 0.0F;
      std::optional<std::size_t> destination;
    };

    struct DividerClick {
      TableColumnId column = 0;
      std::uint32_t time = 0;
      float x = 0.0F;
    };

    void rebuildStrip();
    void updateHeaderLabels();
    [[nodiscard]] const TableColumnSpec* findSpec(TableColumnId id) const;
    [[nodiscard]] float clampColumnWidth(TableColumnId id, float width) const;
    [[nodiscard]] float stripOrigin() const;

    Callbacks m_callbacks;
    std::vector<TableColumnSpec> m_specs;
    TableColumnLayout m_layout;
    std::vector<TableColumnId> m_visibleColumns;
    std::unordered_map<TableColumnId, float> m_preferredWidths;
    std::unordered_map<TableColumnId, float> m_displayWidths;
    std::unordered_map<TableColumnId, float> m_resizeStartWidths;
    std::unordered_map<TableColumnId, float> m_resizeWidths;

    Flex* m_header = nullptr;
    Flex* m_viewport = nullptr;
    Flex* m_strip = nullptr;
    Flex* m_horizontalTrack = nullptr;
    Scrollbar* m_horizontalScrollbar = nullptr;
    std::unordered_map<TableColumnId, Button*> m_headers;
    std::unordered_map<TableColumnId, Separator*> m_markers;
    Separator* m_dropMarker = nullptr;
    Separator* m_bottomDivider = nullptr;

    std::optional<TableColumnId> m_sortColumn;
    TableSortOrder m_sortOrder = TableSortOrder::Ascending;

    std::optional<TableColumnId> m_resizingColumn;
    std::optional<TableColumnId> m_hoverBoundary;
    std::optional<DividerClick> m_dividerClick;
    std::optional<DividerClick> m_dividerPress;
    std::vector<TableColumnId> m_pendingFit;
    std::optional<ColumnDrag> m_columnDrag;

    float m_dragX = 0.0F;
    float m_scrollOffset = 0.0F;
    float m_leftGutter = 0.0F;
    float m_viewportWidth = 0.0F;
    float m_explicitResizeViewport = 0.0F;
    float m_sidePadding = Style::spaceSm;
    float m_gap = Style::spaceSm;
    bool m_visible = true;
  };

} // namespace ui
