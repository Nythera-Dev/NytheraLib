#include "core/input/key_modifiers.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/flex.h"
#include "ui/views/table_header.h"
#include "ui/views/table_row_viewport.h"
#include "wayland/wayland_seat.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <vector>
#include <wayland-client-protocol.h>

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
  PointerEvent
      press{.type = PointerEvent::Type::Button, .time = 10, .button = BTN_LEFT, .pressed = true};
  TEST_CHECK(!header.handlePointer(press, dragStartX, dragStartY));

  const float dragEndX = modBounds.right - 10.0F;
  PointerEvent move{.type = PointerEvent::Type::Motion, .time = 20};
  TEST_CHECK(header.handlePointer(move, dragEndX, dragStartY));

  PointerEvent
      release{.type = PointerEvent::Type::Button, .time = 30, .button = BTN_LEFT, .pressed = false};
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
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 100,
          .button = BTN_LEFT,
          .pressed = true
      },
      edgeX,
      dragStartY
  ));
  TEST_CHECK(header.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 110,
          .button = BTN_LEFT,
          .pressed = false
      },
      edgeX,
      dragStartY
  ));
  TEST_CHECK(header.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 200,
          .button = BTN_LEFT,
          .pressed = true
      },
      edgeX,
      dragStartY
  ));
  header.applyPendingFit(renderer);
  header.applyColumnWidths(600.0F);
  TEST_CHECK(header.preferredWidths().at(2) >= 90.0F);

  // Right-click opens context menu.
  TEST_CHECK(header.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 300,
          .button = BTN_RIGHT,
          .pressed = true
      },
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

  // autoFill + sibling flexWeight must not under-count fixedSum.
  const std::vector<ui::TableColumnSpec> mixedSpecs = {
      {.id = 1,
       .label = "Title",
       .minWidth = 100.0F,
       .defaultWidth = 0.0F,
       .flexWeight = 1.4F,
       .autoFill = true},
      {.id = 2, .label = "Artist", .minWidth = 80.0F, .defaultWidth = 160.0F, .flexWeight = 1.0F},
      {.id = 3, .label = "Duration", .minWidth = 60.0F, .defaultWidth = 80.0F},
  };
  const auto mixedWidths = ui::computeTableColumnWidths(
      mixedSpecs,
      std::array<ui::TableColumnId, 3>{1, 2, 3},
      {},
      600.0F
  );
  TEST_CHECK(std::abs(mixedWidths.at(2) - 160.0F) < 1.0F);
  TEST_CHECK(std::abs(mixedWidths.at(3) - 80.0F) < 1.0F);
  TEST_CHECK(mixedWidths.at(1) > 300.0F && mixedWidths.at(1) < 360.0F);

  // Adaptive compression matches Files when viewport narrows after explicit primary width.
  const std::unordered_map<ui::TableColumnId, float> explicitWidths =
      {{1, 500.0F}, {2, 160.0F}, {3, 80.0F}};
  const auto compressed = ui::computeTableColumnWidths(
      mixedSpecs,
      std::array<ui::TableColumnId, 3>{1, 2, 3},
      explicitWidths,
      400.0F,
      Style::spaceSm,
      Style::spaceSm,
      true
  );
  TEST_CHECK(compressed.at(1) < 500.0F);
  TEST_CHECK(compressed.at(1) >= std::clamp(400.0F * 0.35F, 100.0F, 180.0F) - 0.5F);

  // Shared TableRowViewport + syncLayout + horizontal wheel via containsBodyPoint.
  ui::TableHeader::Callbacks bodyCb;
  bodyCb.containsBodyPoint = [](float x, float y) {
    return x >= 0.0F && x < 300.0F && y >= 36.0F && y < 200.0F;
  };
  ui::TableHeader syncHeader(bodyCb);
  const std::vector<ui::TableColumnSpec> syncSpecs = {
      {.id = 1, .label = "Title", .minWidth = 140.0F, .defaultWidth = 0.0F, .autoFill = true},
      {.id = 2, .label = "Artist", .minWidth = 100.0F, .defaultWidth = 160.0F},
      {.id = 3, .label = "Duration", .minWidth = 72.0F, .defaultWidth = 80.0F},
  };
  syncHeader.setColumns(syncSpecs, {.order = {1, 2, 3}, .visible = {1, 2, 3}});
  syncHeader.applyDefaultColumnTextInsets(1, 0.0F);
  TEST_CHECK(std::abs(syncHeader.columnTextInset(1) - 0.0F) < 0.01F);
  TEST_CHECK(std::abs(syncHeader.columnTextInset(2) - ui::tableColumnTextInset(false)) < 0.01F);
  TEST_CHECK(std::abs(syncHeader.columnTextInset(3) - ui::tableColumnTextInset(true)) < 0.01F);
  auto syncRoot = syncHeader.buildHeader();
  syncRoot->setSize(300.0F, 36.0F);
  syncRoot->layout(renderer);
  (void)syncHeader.syncLayout(renderer, 300.0F, 0.0F);
  TEST_CHECK(syncHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Axis,
          .axis = WL_POINTER_AXIS_HORIZONTAL_SCROLL,
          .axisValue = 32.0
      },
      50.0F,
      80.0F
  ));
  TEST_CHECK(syncHeader.scrollOffset() > 0.0F);
  TEST_CHECK(syncHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Axis,
          .axis = WL_POINTER_AXIS_VERTICAL_SCROLL,
          .axisValue = 32.0
      },
      50.0F,
      80.0F,
      KeyMod::Shift
  ));
  TEST_CHECK(syncHeader.scrollOffset() > 0.0F);

  ui::TableRowViewport viewport(Style::spaceSm, 0.0F, Style::spaceSm);
  auto cell = ui::TableRowViewport::makeCell(160.0F, ui::tableColumnTextInset(false));
  TEST_CHECK(cell->clipChildren());
  viewport.strip()->addChild(std::move(cell));
  viewport.setSize(300.0F, 32.0F);
  viewport.applyViewport(renderer, syncHeader.contentWidth(), 32.0F, syncHeader.scrollOffset());
  TEST_CHECK(viewport.clipChildren());
  TEST_CHECK(std::abs(viewport.strip()->x() + syncHeader.scrollOffset()) < 0.01F);

  // Resizing must fire onDisplayWidthsChanged immediately during Motion (before release)
  // for both secondary columns (with live autoFill absorption) and the primary autoFill column.
  int displayChangedCount = 0;
  std::unordered_map<ui::TableColumnId, float> lastDisplayWidths;
  ui::TableHeader::Callbacks resizeCb;
  resizeCb.onDisplayWidthsChanged = [&](const std::unordered_map<ui::TableColumnId, float>& w) {
    ++displayChangedCount;
    lastDisplayWidths = w;
  };
  ui::TableHeader resizeHeader(resizeCb);
  resizeHeader.setColumns(syncSpecs, {.order = {1, 2, 3}, .visible = {1, 2, 3}});
  auto resizeRoot = resizeHeader.buildHeader();
  resizeRoot->setSize(600.0F, 36.0F);
  resizeRoot->layout(renderer);
  (void)resizeHeader.syncLayout(renderer, 600.0F, 0.0F);
  const float initialTitleW = resizeHeader.columnBounds(1).width();
  const float initialArtistW = resizeHeader.columnBounds(2).width();
  const float artistEdge = resizeHeader.columnBounds(2).right + resizeHeader.gap() * 0.5F;
  displayChangedCount = 0;
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 10,
          .button = BTN_LEFT,
          .pressed = true
      },
      artistEdge,
      18.0F
  ));
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Motion, .time = 20},
      artistEdge + 40.0F,
      18.0F
  ));
  TEST_CHECK(displayChangedCount >= 1);
  TEST_CHECK(std::abs(lastDisplayWidths.at(2) - (initialArtistW + 40.0F)) < 1.0F);
  TEST_CHECK(lastDisplayWidths.at(1) < initialTitleW - 30.0F);
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 30,
          .button = BTN_LEFT,
          .pressed = false
      },
      artistEdge + 40.0F,
      18.0F
  ));

  const float titleBeforePrimaryDrag = resizeHeader.columnBounds(1).width();
  const float titleEdge = resizeHeader.columnBounds(1).right + resizeHeader.gap() * 0.5F;
  displayChangedCount = 0;
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 40,
          .button = BTN_LEFT,
          .pressed = true
      },
      titleEdge,
      18.0F
  ));
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Motion, .time = 50},
      titleEdge + 30.0F,
      18.0F
  ));
  TEST_CHECK(displayChangedCount >= 1);
  TEST_CHECK(std::abs(lastDisplayWidths.at(1) - (titleBeforePrimaryDrag + 30.0F)) < 1.0F);
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 60,
          .button = BTN_LEFT,
          .pressed = false
      },
      titleEdge + 30.0F,
      18.0F
  ));

  // Dragging the primary autoFill column past the viewport edge must retain its chosen width
  // after release (overflow via horizontal scrolling) instead of snapping back to fit.
  const float titleBeforeOverflow = resizeHeader.columnBounds(1).width();
  const float overflowEdge = resizeHeader.columnBounds(1).right + resizeHeader.gap() * 0.5F;
  const float overflowDelta = 420.0F;
  const float expectedOverflowTitle = titleBeforeOverflow + overflowDelta;
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 70,
          .button = BTN_LEFT,
          .pressed = true
      },
      overflowEdge,
      18.0F
  ));
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Motion, .time = 80},
      overflowEdge + overflowDelta,
      18.0F
  ));
  TEST_CHECK(resizeHeader.handlePointer(
      PointerEvent{
          .type = PointerEvent::Type::Button,
          .time = 90,
          .button = BTN_LEFT,
          .pressed = false
      },
      overflowEdge + overflowDelta,
      18.0F
  ));
  (void)resizeHeader.syncLayout(renderer, 600.0F, 0.0F);
  TEST_CHECK(std::abs(resizeHeader.columnBounds(1).width() - expectedOverflowTitle) < 1.0F);
  TEST_CHECK(resizeHeader.contentWidth() > 600.0F);

  // Shrinking the window narrower than the resize viewport re-enables adaptive compression.
  (void)resizeHeader.syncLayout(renderer, 400.0F, 0.0F);
  TEST_CHECK(resizeHeader.columnBounds(1).width() < expectedOverflowTitle);
  TEST_CHECK(resizeHeader.columnBounds(1).width() >= 140.0F - 0.5F);

  // Fit all columns compresses proportionally to fit the viewport when combined minWidths fit.
  std::unordered_map<ui::TableColumnId, float> measuredWidths{
      {1, 500.0F},
      {2, 300.0F},
      {3, 200.0F}
  };
  ui::TableHeader::Callbacks fitCb;
  fitCb.onMeasureColumn = [&](Renderer&, ui::TableColumnId id) { return measuredWidths.at(id); };
  ui::TableHeader fitHeader(fitCb);
  const std::vector<ui::TableColumnSpec> fitSpecs{
      {1, "Title", 100.0F, 120.0F, 0.0F, true, true, true, true},
      {2, "Artist", 80.0F, 100.0F, 0.0F, false, true, true, true},
      {3, "Duration", 60.0F, 80.0F, 0.0F, false, true, true, true},
  };
  fitHeader.setColumns(fitSpecs, {.order = {1, 2, 3}, .visible = {1, 2, 3}});
  auto fitRoot = fitHeader.buildHeader();
  auto fitScrollTrack = fitHeader.buildHorizontalScrollbar();
  fitRoot->setSize(600.0F, 36.0F);
  fitRoot->layout(renderer);
  (void)fitHeader.syncLayout(renderer, 600.0F, 0.0F);
  fitHeader.requestFit(std::nullopt);
  (void)fitHeader.syncLayout(renderer, 600.0F, 0.0F);
  TEST_CHECK(fitHeader.contentWidth() <= 600.5F);
  TEST_CHECK(fitScrollTrack != nullptr && !fitScrollTrack->visible());
  TEST_CHECK(fitHeader.columnBounds(1).width() >= 100.0F - 0.5F);
  TEST_CHECK(fitHeader.columnBounds(2).width() >= 80.0F - 0.5F);
  TEST_CHECK(fitHeader.columnBounds(3).width() >= 60.0F - 0.5F);
  TEST_CHECK(fitHeader.columnBounds(1).width() > fitHeader.columnBounds(2).width());
  TEST_CHECK(fitHeader.columnBounds(2).width() > fitHeader.columnBounds(3).width());

  // When combined minWidths exceed the viewport, fit all clamps to minWidths and keeps scrolling.
  fitRoot->setSize(200.0F, 36.0F);
  fitRoot->layout(renderer);
  (void)fitHeader.syncLayout(renderer, 200.0F, 0.0F);
  fitHeader.requestFit(std::nullopt);
  (void)fitHeader.syncLayout(renderer, 200.0F, 0.0F);
  TEST_CHECK(std::abs(fitHeader.columnBounds(1).width() - 100.0F) < 0.5F);
  TEST_CHECK(std::abs(fitHeader.columnBounds(2).width() - 80.0F) < 0.5F);
  TEST_CHECK(std::abs(fitHeader.columnBounds(3).width() - 60.0F) < 0.5F);
  TEST_CHECK(fitHeader.contentWidth() > 200.0F);
  TEST_CHECK(fitScrollTrack != nullptr && fitScrollTrack->visible());

  // Single-column fit still uses the full measured width even when it causes overflow.
  fitRoot->setSize(600.0F, 36.0F);
  fitRoot->layout(renderer);
  (void)fitHeader.syncLayout(renderer, 600.0F, 0.0F);
  fitHeader.requestFit(1);
  (void)fitHeader.syncLayout(renderer, 600.0F, 0.0F);
  TEST_CHECK(fitHeader.columnBounds(1).width() > 500.0F);
  TEST_CHECK(fitHeader.contentWidth() > 600.0F);

  return 0;
}
