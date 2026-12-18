#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/views/preview_pane_frame.h"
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

  bool closed = false;
  ui::PreviewPaneFrame frame;
  auto root = frame.build({
      .title = "Preview",
      .closeTooltip = "Hide Preview Pane",
      .headerHeight = 36.0F,
      .includeEmptyLabel = true,
      .includeFooter = true,
      .onClose = [&] { closed = true; },
  });

  TEST_CHECK(frame.titleLabel() != nullptr);
  TEST_CHECK(frame.closeButton() != nullptr);
  TEST_CHECK(frame.scrollView() != nullptr);
  TEST_CHECK(frame.body() != nullptr);
  TEST_CHECK(frame.footer() != nullptr);
  TEST_CHECK(frame.emptyLabel() != nullptr);

  frame.setEmptyMessage("Select an item to preview");
  frame.showEmpty(true);
  TEST_CHECK(frame.emptyLabel()->visible());

  auto details = std::make_unique<Flex>();
  details->setDirection(FlexDirection::Vertical);
  ui::buildPreviewDetails(
      *details,
      std::vector<ui::PreviewDetail>{{"Type", "PNG image"}, {"Size", "1.2 MiB"}},
      280.0F
  );
  TEST_CHECK(details->children().size() == 2);
  frame.body()->addChild(std::move(details));

  root->setSize(320.0F, 480.0F);
  root->layout(renderer);

  dispatcher.setSceneRoot(root.get());
  float cx = 0.0F;
  float cy = 0.0F;
  Node::absolutePosition(frame.closeButton(), cx, cy);
  dispatcher.pointerMotion(cx + 8.0F, cy + 8.0F, 1);
  dispatcher.pointerButton(cx + 8.0F, cy + 8.0F, BTN_LEFT, true, 2, 11, false);
  dispatcher.pointerButton(cx + 8.0F, cy + 8.0F, BTN_LEFT, false, 3, 12, false);
  TEST_CHECK(closed);

  frame.detach();
  TEST_CHECK(frame.root() == nullptr);
  return 0;
}
