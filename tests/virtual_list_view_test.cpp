#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/scroll_view.h"
#include "ui/controls/virtual_list_view.h"
#include "ui/views/view_selection.h"
#include "wayland/wayland_seat.h"

#include <linux/input-event-codes.h>
#include <memory>
#include <string>
#include <vector>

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

  class TestAdapter final : public VirtualListAdapter, public VirtualListInputAdapter {
  public:
    std::vector<std::string> items;
    ui::ViewSelectionController selection;
    std::optional<std::size_t> secondaryClicked;
    std::optional<std::size_t> activated;
    VirtualListView* list = nullptr;

    std::size_t itemCount() const override { return items.size(); }
    bool itemInteractive(std::size_t) const override { return true; }
    float measureItem(Renderer&, std::size_t, float) override { return 32.0F; }
    std::unique_ptr<Node> createItem() override {
      auto row = std::make_unique<Flex>();
      row->setDirection(FlexDirection::Horizontal);
      row->addChild(std::make_unique<Label>());
      return row;
    }
    void bindItem(Renderer&, Node& item, std::size_t index, float, bool hovered) override {
      auto& row = static_cast<Flex&>(item);
      auto* label = static_cast<Label*>(row.children().front().get());
      label->setText(items[index]);
      ui::applyViewRowState(row, selection.isSelected(index), hovered);
    }
    void onActivate(std::size_t index) override { activated = index; }
    void onPointerEvent(std::size_t index, const InputArea::PointerData& event) override {
      if (!event.pressed) {
        return;
      }
      if (event.button == BTN_RIGHT) {
        selection.handlePointerPress(index, items.size(), BTN_RIGHT, 0U);
        secondaryClicked = index;
        if (list) {
          list->notifyDataChanged();
        }
        return;
      }
      if (event.button == BTN_LEFT) {
        selection.handlePointerPress(index, items.size(), BTN_LEFT, 0U);
        if (list) {
          list->notifyDataChanged();
        }
      }
    }
    void onKeyEvent(std::size_t index, const InputArea::KeyData& event) override {
      if (!event.pressed) {
        return;
      }
      if (const auto next = selection.handleKeyDown(index, items.size(), event.sym, event.modifiers)) {
        if (list) {
          list->ensureIndexVisible(*next);
          list->notifyDataChanged();
        }
      }
    }
  };

} // namespace

int main() {
  StubRenderer renderer;
  InputDispatcher dispatcher;

  TestAdapter adapter;
  for (int i = 0; i < 40; ++i) {
    adapter.items.push_back("Row " + std::to_string(i));
  }

  auto list = std::make_unique<VirtualListView>();
  adapter.list = list.get();
  list->setAdapter(&adapter);
  list->setSize(400.0F, 160.0F);
  list->layout(renderer);

  TEST_CHECK(list->contentViewportWidth() > 350.0F);

  dispatcher.setSceneRoot(list.get());
  // Left-click row 1.
  dispatcher.pointerMotion(40.0F, 48.0F, 1);
  dispatcher.pointerButton(40.0F, 48.0F, BTN_LEFT, true, 2, 11, false);
  dispatcher.pointerButton(40.0F, 48.0F, BTN_LEFT, false, 3, 12, false);
  TEST_CHECK(adapter.selection.isSelected(1));
  TEST_CHECK(adapter.activated == std::optional<std::size_t>(1));

  // Right-click on already-selected row 1 preserves selection.
  dispatcher.pointerButton(40.0F, 48.0F, BTN_RIGHT, true, 4, 15, false);
  TEST_CHECK(adapter.secondaryClicked == std::optional<std::size_t>(1));
  TEST_CHECK(adapter.selection.isSelected(1));

  // ensureIndexVisible scrolls down to row 30.
  list->ensureIndexVisible(30);
  list->layout(renderer);
  TEST_CHECK(list->scrollView().scrollOffset() > 500.0F);

  return 0;
}
