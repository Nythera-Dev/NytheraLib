#include "render/animation/animation_manager.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/rect_node.h"
#include "test_check.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/label.h"
#include "ui/controls/segmented.h"
#include "ui/style.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <thread>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace {

  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view text,
        float fontSize,
        const TextFont&,
        float maxWidth,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      float width = static_cast<float>(text.size()) * 8.0F;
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
  Segmented control;
  control.addOption("First");
  control.addOption("Unavailable");
  control.addOption("Last");
  int changes = 0;
  control.setOnChange([&](std::size_t) { ++changes; });
  control.setSelectedIndexSilently(2);
  TEST_CHECK(control.selectedIndex() == 2 && changes == 0);
  control.setOptionEnabled(1, false);
  control.setEnabled(false);
  control.setEnabled(true);
  InputDispatcher input;
  input.setSceneRoot(&control);
  input.setFocus(control.focusArea());
  input.keyEvent(XKB_KEY_Left, 0, 0, true);
  TEST_CHECK(control.selectedIndex() == 0 && changes == 1);
  Style::setRtl(true);
  input.keyEvent(XKB_KEY_Left, 0, 0, true);
  TEST_CHECK(control.selectedIndex() == 2 && changes == 2);
  Style::setRtl(false);
  control.setEnabled(false);
  input.keyEvent(XKB_KEY_Left, 0, 0, true);
  TEST_CHECK(!input.focusedArea() && changes == 2);
  input.setSceneRoot(nullptr);

  // Regression: text-only Segmented with setScale/setFontSize must not create phantom glyphs,
  // and must keep equal horizontal padding around selected labels statically and after sliding.
  StubRenderer renderer;
  AnimationManager anim;
  Segmented sectionBar;
  sectionBar.setAnimationManager(&anim);
  sectionBar.addOption("Theme");
  sectionBar.addOption("Interface");
  sectionBar.addOption("Motion");
  sectionBar.addOption("Borders & Shadows");
  sectionBar.setScale(1.0F);
  sectionBar.setFontSize(Style::fontSizeCaption);
  sectionBar.layout(renderer);

  std::vector<Button*> buttons;
  Box* pill = nullptr;
  for (const auto& child : sectionBar.children()) {
    if (auto* btn = dynamic_cast<Button*>(child.get())) {
      buttons.push_back(btn);
      TEST_CHECK(btn->glyph() == nullptr);
      TEST_CHECK(btn->label() != nullptr);
    } else if (auto* box = dynamic_cast<Box*>(child.get()); box && (box->zIndex() < 0)) {
      pill = box;
    }
  }
  TEST_CHECK(buttons.size() == 4);
  TEST_CHECK(pill != nullptr);

  const auto checkPillCentered = [&](std::size_t idx) {
    Button* btn = buttons[idx];
    Label* lbl = btn->label();
    const float pillLeft = pill->x();
    const float pillRight = pill->x() + pill->width();
    const float labelLeft = btn->x() + lbl->x();
    const float labelRight = labelLeft + lbl->width();
    const float leftPad = labelLeft - pillLeft;
    const float rightPad = pillRight - labelRight;
    TEST_CHECK(std::abs(leftPad - rightPad) <= 0.5F);
  };

  checkPillCentered(0); // Theme

  sectionBar.setSelectedIndex(2); // Motion
  sectionBar.layout(renderer);
  std::this_thread::sleep_for(std::chrono::milliseconds(90));
  anim.tick(90.0F); // Mid-transition
  TEST_CHECK(pill->x() > buttons[0]->x() && pill->x() < buttons[2]->x());
  std::this_thread::sleep_for(std::chrono::milliseconds(110));
  anim.tick(110.0F);    // Completed (200 ms >= 180 ms)
  checkPillCentered(2); // Motion

  // Outer-corner geometry follows visual left/right in RTL and updates on direction change.
  const float r = Style::scaledRadiusMd(1.0F);
  const auto checkRadii = [](const Button* btn, Radii expected) {
    const RectNode* bg = nullptr;
    for (const auto& child : btn->children()) {
      if (const auto* rect = dynamic_cast<const RectNode*>(child.get())) {
        bg = rect;
        break;
      }
    }
    TEST_CHECK(bg != nullptr);
    const Radii actual = bg->style().radius;
    TEST_CHECK(std::abs(actual.tl - expected.tl) <= 0.001F);
    TEST_CHECK(std::abs(actual.tr - expected.tr) <= 0.001F);
    TEST_CHECK(std::abs(actual.br - expected.br) <= 0.001F);
    TEST_CHECK(std::abs(actual.bl - expected.bl) <= 0.001F);
  };
  Style::setRtl(false);
  sectionBar.layout(renderer);
  checkRadii(buttons[0], Radii{r, 0.0F, 0.0F, r});
  checkRadii(buttons[1], Radii{0.0F});
  checkRadii(buttons[3], Radii{0.0F, r, r, 0.0F});

  Style::setRtl(true);
  sectionBar.layout(renderer);
  checkRadii(buttons[0], Radii{0.0F, r, r, 0.0F});
  checkRadii(buttons[1], Radii{0.0F});
  checkRadii(buttons[3], Radii{r, 0.0F, 0.0F, r});

  Style::setRtl(false);
  sectionBar.layout(renderer);
  checkRadii(buttons[0], Radii{r, 0.0F, 0.0F, r});
  checkRadii(buttons[3], Radii{0.0F, r, r, 0.0F});

  Segmented single;
  single.addOption("Only");
  single.layout(renderer);
  for (const auto& child : single.children()) {
    if (auto* btn = dynamic_cast<Button*>(child.get())) {
      checkRadii(btn, Radii{r, r, r, r});
    }
  }
}
