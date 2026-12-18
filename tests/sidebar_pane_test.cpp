#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/views/pane_divider.h"
#include "ui/views/sidebar_pane.h"
#include "wayland/wayland_seat.h"

#include <linux/input-event-codes.h>

namespace {

  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view text,
        float fontSize,
        const TextFont&,
        float,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      const float width = static_cast<float>(text.size()) * 8.0F;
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

  auto root = std::make_unique<Flex>();
  root->setDirection(FlexDirection::Horizontal);
  root->setAlign(FlexAlign::Stretch);

  auto sidebar = std::make_unique<Flex>();
  ui::styleSidebarPane(*sidebar);
  sidebar->setMinWidth(220.0F);
  sidebar->setMaxWidth(220.0F);

  bool toggled = false;
  bool clicked = false;
  auto section = ui::makeSidebarSection({
      .title = "Navigation",
      .expanded = true,
      .tabFocusKey = "nav-group",
      .onToggle = [&](bool exp) { toggled = !exp; },
  });
  auto navRow = ui::makeSidebarNavRow({
      .label = "Home",
      .icon = "home",
      .tabFocusKey = "nav-home",
      .selected = true,
      .submenu = true,
      .onClick = [&] { clicked = true; },
  });
  TEST_CHECK(navRow->label() != nullptr);
  TEST_CHECK(navRow->label()->fontSize() == Style::fontSizeCaption);
  TEST_CHECK(navRow->label()->font().weight == FontWeight::Normal);
  TEST_CHECK(section.body->paddingLeft() == ui::kSidebarSubmenuIndent);
  auto mutedRow = ui::makeSidebarNavRow({
      .label = "Offline Share",
      .icon = "server",
      .muted = true,
      .enabled = false,
  });
  auto line = ui::makeSidebarInsertionLine();
  TEST_CHECK(!line->visible());

  Button* navBtn = navRow.get();
  section.body->addChild(std::move(navRow));
  section.body->addChild(std::move(mutedRow));
  section.body->addChild(std::move(line));
  sidebar->addChild(std::move(section.root));

  float dividerWidth = 220.0F;
  float committedWidth = 0.0F;
  ui::PaneDivider divider({
      .trailing = false,
      .clampWidth = [](float w) { return std::clamp(w, 180.0F, 360.0F); },
      .onWidthChanged = [&](float w) { dividerWidth = w; },
      .onCommitWidth = [&](float w) { committedWidth = w; },
  });

  Flex* sidebarPtr = static_cast<Flex*>(root->addChild(std::move(sidebar)));
  root->addChild(divider.buildNode());
  root->setSize(800.0F, 600.0F);
  root->layout(renderer);

  dispatcher.setSceneRoot(root.get());
  TEST_CHECK(navBtn->visible());
  TEST_CHECK(section.body->visible());

  // Click section header to collapse.
  float hx = 0.0F;
  float hy = 0.0F;
  Node::absolutePosition(section.header, hx, hy);
  dispatcher.pointerMotion(hx + 10.0F, hy + 10.0F, 1);
  dispatcher.pointerButton(hx + 10.0F, hy + 10.0F, BTN_LEFT, true, 2, 11, false);
  dispatcher.pointerButton(hx + 10.0F, hy + 10.0F, BTN_LEFT, false, 3, 12, false);
  TEST_CHECK(toggled);
  TEST_CHECK(!section.body->visible());

  // Re-expand programmatically and click nav row.
  section.setExpanded(true);
  root->layout(renderer);
  TEST_CHECK(section.body->visible());
  float nx = 0.0F;
  float ny = 0.0F;
  Node::absolutePosition(navBtn, nx, ny);
  dispatcher.pointerMotion(nx + 10.0F, ny + 10.0F, 4);
  dispatcher.pointerButton(nx + 10.0F, ny + 10.0F, BTN_LEFT, true, 5, 21, false);
  dispatcher.pointerButton(nx + 10.0F, ny + 10.0F, BTN_LEFT, false, 6, 22, false);
  TEST_CHECK(clicked);

  // Drag PaneDivider to resize sidebar.
  float dx = 0.0F;
  float dy = 0.0F;
  Node::absolutePosition(divider.node(), dx, dy);
  TEST_CHECK(divider.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 30, .button = BTN_LEFT, .pressed = true},
      dx + 1.0F,
      dy + 40.0F,
      sidebarPtr->width()
  ));
  TEST_CHECK(divider.resizing());
  TEST_CHECK(!divider.node()->children().empty());
  const auto* dividerLine = static_cast<const Flex*>(divider.node()->children().front().get());
  TEST_CHECK(dividerLine->minWidth() == 2.0F);
  TEST_CHECK(divider.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Motion, .time = 35},
      dx + 41.0F,
      dy + 40.0F,
      dividerWidth
  ));
  TEST_CHECK(dividerWidth >= 259.0F && dividerWidth <= 261.0F);
  TEST_CHECK(divider.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 40, .button = BTN_LEFT, .pressed = false},
      dx + 41.0F,
      dy + 40.0F,
      dividerWidth
  ));
  TEST_CHECK(!divider.resizing());
  TEST_CHECK(committedWidth >= 259.0F && committedWidth <= 261.0F);

  return 0;
}
