#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/node.h"
#include "ui/controls/list_selection.h"
#include "ui/controls/virtual_list_view.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <memory>
#include <print>
#include <utility>
#include <vector>

namespace {
  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view,
        float fontSize,
        const TextFont&,
        float,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      return TextMetrics{.bottom = fontSize};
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

    TextMetrics measureGlyph(char32_t, float) override { return {}; }
    TextureManager& textureManager() override { std::abort(); }
    [[nodiscard]] float renderScale() const noexcept override { return 1.0F; }
  };

  struct RecordedPointerEvent {
    std::size_t index = 0;
    std::uint32_t button = 0;
    bool pressed = false;
  };

  class InputTestAdapter final : public VirtualListAdapter, public VirtualListInputAdapter {
  public:
    [[nodiscard]] std::size_t itemCount() const override { return 2; }
    [[nodiscard]] bool itemInteractive(std::size_t) const override { return true; }
    [[nodiscard]] float measureItem(Renderer&, std::size_t, float) override { return 32.0F; }
    [[nodiscard]] std::unique_ptr<Node> createItem() override {
      auto node = std::make_unique<Node>();
      node->setSize(300.0F, 32.0F);
      return node;
    }
    void bindItem(Renderer&, Node& item, std::size_t, float width, bool) override {
      item.setSize(width, 32.0F);
    }
    void onPointerEvent(std::size_t index, const InputArea::PointerData& event) override {
      events.push_back({.index = index, .button = event.button, .pressed = event.pressed});
    }

    std::vector<RecordedPointerEvent> events;
  };

  class PlainTestAdapter final : public VirtualListAdapter {
  public:
    [[nodiscard]] std::size_t itemCount() const override { return 2; }
    [[nodiscard]] bool itemInteractive(std::size_t) const override { return true; }
    [[nodiscard]] float measureItem(Renderer&, std::size_t, float) override { return 32.0F; }
    [[nodiscard]] std::unique_ptr<Node> createItem() override {
      auto node = std::make_unique<Node>();
      node->setSize(300.0F, 32.0F);
      return node;
    }
    void bindItem(Renderer&, Node& item, std::size_t, float width, bool) override {
      item.setSize(width, 32.0F);
    }
    void onActivate(std::size_t index) override { activatedIndex = index; }

    std::optional<std::size_t> activatedIndex;
  };

  bool expect(bool condition, const char* message) {
    std::println("{}: {}", condition ? "ok" : "FAIL", message);
    return condition;
  }
} // namespace

int main() {
  ListSelection selection;
  bool ok = true;
  selection.select(1, 5, 0);
  ok &= expect(selection.indices() == ListSelection::Container{1}, "plain click selects one row");
  selection.select(3, 5, KeyMod::Ctrl);
  ok &= expect(selection.indices() == ListSelection::Container{1, 3}, "Ctrl click adds a row");
  selection.select(4, 5, KeyMod::Shift);
  ok &= expect(selection.indices() == ListSelection::Container{3, 4}, "Shift selects anchor range");
  selection.select(0, 5, KeyMod::Ctrl | KeyMod::Shift);
  ok &= expect(
      selection.indices() == ListSelection::Container{0, 1, 2, 3, 4},
      "Ctrl+Shift adds a range to the existing selection"
  );

  selection.clear();
  const std::vector<std::size_t> occurrences{7, 2, 9, 4};
  selection.select(0, occurrences, 0);
  selection.select(2, occurrences, KeyMod::Shift);
  ok &= expect(
      selection.indices() == ListSelection::Container{7, 2, 9},
      "range follows displayed order across non-selectable row gaps"
  );
  selection.clear();
  const std::vector<std::size_t> repeatedTrackOccurrences{3, 8};
  selection.select(0, repeatedTrackOccurrences, 0);
  selection.select(1, repeatedTrackOccurrences, KeyMod::Ctrl);
  ok &= expect(
      selection.indices() == ListSelection::Container{3, 8},
      "duplicate track entries remain distinct by occurrence"
  );

  StubRenderer renderer;
  VirtualListView list;
  InputTestAdapter inputAdapter;
  list.setAdapter(&inputAdapter);
  list.arrange(renderer, {0.0F, 0.0F, 300.0F, 120.0F});

  InputDispatcher dispatcher;
  dispatcher.setSceneRoot(&list);
  ok &= expect(
      dispatcher.pointerButton(20.0F, 16.0F, BTN_RIGHT, true, 1, 1, false),
      "VirtualListInputAdapter accepts BTN_RIGHT press"
  );
  ok &= expect(
      dispatcher.pointerButton(20.0F, 16.0F, BTN_RIGHT, false, 2, 2, false),
      "VirtualListInputAdapter accepts BTN_RIGHT release"
  );
  ok &= expect(
      inputAdapter.events.size() == 2
          && inputAdapter.events[0].index == 0
          && inputAdapter.events[0].button == BTN_RIGHT
          && inputAdapter.events[0].pressed
          && inputAdapter.events[1].index == 0
          && inputAdapter.events[1].button == BTN_RIGHT
          && !inputAdapter.events[1].pressed,
      "VirtualListInputAdapter receives BTN_RIGHT press and release via InputDispatcher"
  );

  PlainTestAdapter plainAdapter;
  list.setAdapter(&plainAdapter);
  list.arrange(renderer, {0.0F, 0.0F, 300.0F, 120.0F});
  ok &= expect(
      !dispatcher.pointerButton(20.0F, 16.0F, BTN_RIGHT, true, 3, 3, false),
      "plain VirtualListAdapter ignores BTN_RIGHT press"
  );
  ok &= expect(
      !dispatcher.pointerButton(20.0F, 16.0F, BTN_RIGHT, false, 4, 4, false),
      "plain VirtualListAdapter ignores BTN_RIGHT release"
  );
  ok &= expect(
      !plainAdapter.activatedIndex.has_value(),
      "plain VirtualListAdapter does not activate on BTN_RIGHT"
  );
  ok &= expect(
      dispatcher.pointerButton(20.0F, 16.0F, BTN_LEFT, true, 5, 5, false)
          && dispatcher.pointerButton(20.0F, 16.0F, BTN_LEFT, false, 6, 6, false)
          && plainAdapter.activatedIndex == std::optional<std::size_t>{0},
      "plain VirtualListAdapter still activates on BTN_LEFT"
  );
  return ok ? 0 : 1;
}
