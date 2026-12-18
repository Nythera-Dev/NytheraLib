#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/flex.h"
#include "ui/views/table_header.h"
#include "wayland/wayland_seat.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <vector>

namespace {

  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view text,
        float fontSize,
        const TextFont&,
        float maxWidth,
        int maxLines,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      constexpr float kAdvance = 8.0F;
      float width = static_cast<float>(text.size()) * kAdvance;
      if (maxWidth > 0.0F && width > maxWidth) {
        width = maxWidth;
      }
      return TextMetrics{.width = width, .right = width, .bottom = fontSize, .lineCount = 1};
    }
    TextMetrics measureFont(float fontSize, const TextFont&) override {
      return TextMetrics{.bottom = fontSize};
    }
    void measureTextCursorStops(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        std::vector<float>&,
        const TextFont&
    ) override {}
    void measureTextCursorStopsWrapped(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        float,
        std::vector<TextCursorStop>&,
        const TextFont&
    ) override {}
    TextMetrics measureGlyph(char32_t, float) override {
      return {.width = 16.0F, .right = 16.0F, .bottom = 16.0F};
    }
    TextureManager& textureManager() override { std::abort(); }
    [[nodiscard]] float renderScale() const noexcept override { return 1.0F; }
  };

} // namespace

int main() {
  StubRenderer renderer;
  InputDispatcher dispatcher;

  std::vector<ui::TableColumnId> sortedCalls;
  std::optional<ui::TableColumnId> contextCol;
  bool contextOpened = false;

  ui::TableHeader::Callbacks cb;
  cb.onSortRequested = [&](ui::TableColumnId id) { sortedCalls.push_back(id); };
  cb.onHeaderContextMenu = [&](std::optional<ui::TableColumnId> col, float, float) {
    contextOpened = true;
    contextCol = col;
  };
  cb.onMeasureColumn = [](Renderer&, ui::TableColumnId id) -> float {
    return id == 1 ? 240.0F : 90.0F;
  };
  cb.onCancelPointerCapture = [&] { dispatcher.cancelPointerCapture(); };
  cb.onPointerLeave = [&] { dispatcher.pointerLeave(); };

  ui::TableHeader header(cb);
  std::vector<ui::TableColumnSpec> specs = {
      {.id = 1, .label = "Name", .minWidth = 80.0F, .defaultWidth = 0.0F, .autoFill = true},
      {.id = 2, .label = "Size", .minWidth = 48.0F, .defaultWidth = 100.0F},
      {.id = 3, .label = "Modified", .minWidth = 60.0F, .defaultWidth = 140.0F},
  };
  ui::TableColumnLayout layout{.order = {1, 2, 3}, .visible = {1, 2, 3}};
  header.setColumns(specs, layout, {{1, 0.0F}, {2, 100.0F}, {3, 140.0F}});

  auto root = std::make_unique<Flex>();
  root->setDirection(FlexDirection::Vertical);
  root->setAlign(FlexAlign::Stretch);
  root->addChild(header.buildHeader());
  root->addChild(header.buildHorizontalScrollbar());

  root->setSize(600.0F, 80.0F);
  root->layout(renderer);
  header.applyColumnWidths(600.0F);
  root->layout(renderer);
  header.arrangeAfterWidthChange(renderer);
  header.positionColumnMarkers();

  const auto nameBounds = header.columnBounds(1);
  const auto sizeBounds = header.columnBounds(2);
  const auto modBounds = header.columnBounds(3);
  TEST_CHECK(nameBounds.width() > 300.0F);
  TEST_CHECK(std::abs(sizeBounds.width() - 100.0F) < 1.0F);
  TEST_CHECK(std::abs(modBounds.width() - 140.0F) < 1.0F);

  // Dragging a column header must reorder and NEVER trigger sort.
  const float dragStartX = nameBounds.left + 20.0F;
  const float dragStartY = 18.0F;
  PointerEvent press{.type = PointerEvent::Type::Button, .time = 10, .button = BTN_LEFT, .pressed = true};
  TEST_CHECK(!header.handlePointer(press, dragStartX, dragStartY));

  const float dragEndX = modBounds.right - 10.0F;
  PointerEvent move{.type = PointerEvent::Type::Motion, .time = 20};
  TEST_CHECK(header.handlePointer(move, dragEndX, dragStartY));

  PointerEvent release{.type = PointerEvent::Type::Button, .time = 30, .button = BTN_LEFT, .pressed = false};
  TEST_CHECK(header.handlePointer(release, dragEndX, dragStartY));
  TEST_CHECK(sortedCalls.empty());
  TEST_CHECK(header.visibleColumns() == (std::vector<ui::TableColumnId>{2, 3, 1}));

  // Normal click without drag triggers sort via dispatcher/Button.
  dispatcher.setSceneRoot(root.get());
  header.applyColumnWidths(600.0F);
  root->layout(renderer);
  header.arrangeAfterWidthChange(renderer);
  const auto newSizeBounds = header.columnBounds(2);
  const float clickX = newSizeBounds.left + 10.0F;
  dispatcher.pointerMotion(clickX, dragStartY, 1);
  dispatcher.pointerButton(clickX, dragStartY, BTN_LEFT, true, 2, 41, false);
  dispatcher.pointerButton(clickX, dragStartY, BTN_LEFT, false, 3, 42, false);
  TEST_CHECK(sortedCalls.size() == 1 && sortedCalls.front() == 2);

  // Double-click on divider auto-fits column.
  const float edgeX = newSizeBounds.right + header.gap() * 0.5F;
  TEST_CHECK(header.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 100, .button = BTN_LEFT, .pressed = true},
      edgeX,
      dragStartY
  ));
  TEST_CHECK(header.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 110, .button = BTN_LEFT, .pressed = false},
      edgeX,
      dragStartY
  ));
  TEST_CHECK(header.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 200, .button = BTN_LEFT, .pressed = true},
      edgeX,
      dragStartY
  ));
  header.applyPendingFit(renderer);
  header.applyColumnWidths(600.0F);
  TEST_CHECK(header.preferredWidths().at(2) >= 90.0F);

  // Right-click opens context menu.
  TEST_CHECK(header.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 300, .button = BTN_RIGHT, .pressed = true},
      clickX,
      dragStartY
  ));
  TEST_CHECK(contextOpened);
  TEST_CHECK(contextCol == std::optional<ui::TableColumnId>(2));

  // Flex-weighted columns (Resonance style).
  ui::TableHeader flexHeader;
  std::vector<ui::TableColumnSpec> flexSpecs = {
      {.id = 1, .label = "Title", .minWidth = 80.0F, .flexWeight = 1.0F},
      {.id = 2, .label = "Artist", .minWidth = 80.0F, .flexWeight = 1.0F},
      {.id = 3, .label = "Duration", .minWidth = 68.0F, .defaultWidth = 74.0F},
  };
  flexHeader.setColumns(flexSpecs, {.order = {1, 2, 3}, .visible = {1, 2, 3}});
  auto flexRoot = flexHeader.buildHeader();
  flexRoot->setSize(500.0F, 36.0F);
  flexRoot->layout(renderer);
  flexHeader.applyColumnWidths(500.0F);
  TEST_CHECK(flexHeader.columnBounds(1).width() > 150.0F);
  TEST_CHECK(flexHeader.columnBounds(2).width() > 150.0F);
  TEST_CHECK(std::abs(flexHeader.columnBounds(3).width() - 74.0F) < 1.0F);

  return 0;
}
