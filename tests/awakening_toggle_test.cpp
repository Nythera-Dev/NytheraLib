#include "render/animation/animation_manager.h"
#include "render/animation/motion_service.h"
#include "render/render_context.h"
#include "render/render_target.h"
#include "render/scene/awakening_glyph_node.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/rect_node.h"
#include "test_check.h"
#include "ui/controls/awakening_toggle.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <array>
#include <cairo.h>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <librsvg/rsvg.h>
#include <linux/input-event-codes.h>
#include <memory>
#include <numeric>
#include <thread>
#include <vector>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace {

  constexpr int kWidth = 903;
  constexpr int kHeight = 741;
  using Pixels = std::vector<unsigned char>;

  template <class Draw> Pixels capture(Draw draw) {
    const auto surface = std::unique_ptr<cairo_surface_t, decltype(&cairo_surface_destroy)>(
        cairo_image_surface_create(CAIRO_FORMAT_A8, kWidth, kHeight),
        cairo_surface_destroy
    );
    const auto cr = std::unique_ptr<cairo_t, decltype(&cairo_destroy)>(
        cairo_create(surface.get()),
        cairo_destroy
    );
    cairo_set_source_rgba(cr.get(), 1, 1, 1, 1);
    draw(cr.get());
    TEST_CHECK(cairo_status(cr.get()) == CAIRO_STATUS_SUCCESS);
    cairo_surface_flush(surface.get());
    const auto* data = cairo_image_surface_get_data(surface.get());
    const int stride = cairo_image_surface_get_stride(surface.get());
    Pixels pixels;
    pixels.reserve(kWidth * kHeight);
    for (int y = 0; y < kHeight; ++y) {
      pixels.insert(pixels.end(), data + y * stride, data + y * stride + kWidth);
    }
    return pixels;
  }

  void checkContours() {
    const char* root = std::getenv("NYTHERA_LIB_ASSETS_DIR");
    TEST_CHECK(root != nullptr);
    const auto path = std::filesystem::path(root) / "nythera-glyph-vector.svg";
    const auto svg = std::unique_ptr<RsvgHandle, decltype(&g_object_unref)>(
        rsvg_handle_new_from_file(path.c_str(), nullptr),
        g_object_unref
    );
    TEST_CHECK(svg != nullptr);
    const auto source = capture([&](cairo_t* cr) {
      const RsvgRectangle viewport{0, 0, kWidth, kHeight};
      TEST_CHECK(rsvg_handle_render_document(svg.get(), cr, &viewport, nullptr));
    });
    const auto final = capture([](cairo_t* cr) { awakening::paintMark(cr, 1); });
    TEST_CHECK(source == final);

    auto pixel = [](const auto& pixels, int x, int y) {
      return pixels[static_cast<std::size_t>(y) * kWidth + x];
    };
    int previousCoverage = 0;
    for (const double progress : std::array{0., .12, .3, .5, .75, .95, 1.}) {
      const auto frame = capture([&](cairo_t* cr) { awakening::paintMark(cr, progress); });
      const int coverage = std::accumulate(frame.begin(), frame.end(), 0);
      if (progress == 0.) {
        TEST_CHECK(coverage == 0);
      } else {
        TEST_CHECK(coverage > previousCoverage);
      }
      if (progress == .12) {
        TEST_CHECK(pixel(frame, 232, 372) > 0);  // Body at the left side of the ring.
        TEST_CHECK(pixel(frame, 133, 372) == 0); // Detached arc has yet to grow.
        TEST_CHECK(pixel(frame, 454, 12) == 0);  // Upper tendril has yet to reach its tip.
      }
      if (progress == 1.) {
        TEST_CHECK(pixel(frame, 133, 372) > 0);
        TEST_CHECK(pixel(frame, 454, 12) > 0);
      }
      // Ignore subpixel differences at the clipping edge. Visible interior
      // ink must stay within the source even at the rounded advancing tips.
      for (std::size_t i = 0; i < frame.size(); ++i) {
        TEST_CHECK(source[i] != 0 || frame[i] < 16);
      }
      previousCoverage = coverage;
    }
  }

  void checkControl() {
    RenderContext context;
    ScaledRenderer renderer(context, 1);
    AnimationManager manager;
    AwakeningToggle horizontal;
    AwakeningToggle radial(AwakeningVariant::Radial);
    horizontal.setDimensions({.height = 104, .travel = 88, .glyphSize = 96});
    radial.setDimensions({.height = 104, .travel = 88, .glyphSize = 96});
    horizontal.layout(renderer);
    radial.layout(renderer);
    TEST_CHECK(horizontal.width() == 192 && radial.width() == 104);
    TEST_CHECK(horizontal.height() == 104 && radial.height() == 104);

    AwakeningToggle compact;
    const auto& compactMark = *compact.children()[1];
    const float originalFrame = compactMark.width();
    compact.setDimensions({.height = 17, .travel = 18});
    compact.layout(renderer);
    TEST_CHECK(compact.width() == 35 && compact.height() == 17);
    TEST_CHECK(std::abs(compactMark.width() - originalFrame) < .001F);
    TEST_CHECK(compactMark.y() < 0 && compactMark.y() + compactMark.height() > compact.height());
    TEST_CHECK(!compact.clipChildren());
    const float offCenterX = compactMark.x() + compactMark.width() * .5F;
    TEST_CHECK(std::abs(offCenterX - 8.5F) < .001F);
    compact.setCheckedImmediate(true);
    TEST_CHECK(std::abs(compactMark.x() + compactMark.width() * .5F - offCenterX - 18.0F) < .001F);
    TEST_CHECK(compactMark.x() + compactMark.width() > compact.width());

    int changes = 0;
    horizontal.setOnChange([&](bool) { ++changes; });
    horizontal.setAnimationManager(&manager);
    horizontal.setAnimationDuration(1000);
    horizontal.setChecked(true);
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    manager.tick(0);
    const auto& mark = *horizontal.children()[1];
    const float beforeReverse = mark.x();
    TEST_CHECK(beforeReverse > 0 && beforeReverse < 88);
    horizontal.setChecked(false);
    TEST_CHECK(mark.x() == beforeReverse);
    TEST_CHECK(manager.hasActive());
    horizontal.setCheckedImmediate(false);
    TEST_CHECK(mark.x() == 0 && !manager.hasActive() && changes == 0);

    const auto& radialMark = *radial.children()[1];
    TEST_CHECK(radialMark.x() == 0 && radialMark.rotation() < 0);
    radial.setCheckedImmediate(true);
    TEST_CHECK(radialMark.x() == 0 && radialMark.rotation() == 0);

    MotionService::instance().setEnabled(false);
    horizontal.setChecked(true);
    TEST_CHECK(mark.x() == 88 && !manager.hasActive());
    MotionService::instance().setEnabled(true);
    horizontal.setAnimationDuration(0);
    horizontal.setChecked(false);
    TEST_CHECK(mark.x() == 0 && !manager.hasActive());

    const auto& housing = static_cast<RectNode&>(*horizontal.children()[0]);
    const auto originalPalette = palette;
    auto newPalette = originalPalette;
    newPalette.surfaceContainerLow = rgba(.2F, .3F, .4F, 1.0F);
    setPalette(newPalette);
    TEST_CHECK(housing.style().fill == newPalette.surfaceContainerLow);
    setPalette(originalPalette);

    InputDispatcher input;
    input.setSceneRoot(&horizontal);
    input.pointerEnter(52, 52, 1);
    TEST_CHECK(horizontal.hovered());
    TEST_CHECK(input.cycleTabFocus(false));
    TEST_CHECK(horizontal.focused() && housing.style().borderWidth == Style::focusRingWidth);
    input.keyEvent(XKB_KEY_space, ' ', 0, true);
    TEST_CHECK(horizontal.checked() && changes == 1);
    input.keyEvent(XKB_KEY_space, ' ', 0, true, false, true);
    TEST_CHECK(horizontal.checked() && changes == 1);
    TEST_CHECK(input.pointerButton(52, 52, BTN_LEFT, true, 2, 1, false));
    TEST_CHECK(housing.style().borderWidth == Style::borderWidth);
    TEST_CHECK(input.pointerButton(52, 52, BTN_LEFT, false, 3, 2, false));
    TEST_CHECK(!horizontal.checked() && changes == 2);
    TEST_CHECK(horizontal.focused() && housing.style().borderWidth == Style::borderWidth);
    input.keyEvent(XKB_KEY_space, ' ', 0, true);
    TEST_CHECK(horizontal.checked() && changes == 3);
    TEST_CHECK(housing.style().borderWidth == Style::focusRingWidth);
    horizontal.setCheckedImmediate(false);
    horizontal.setEnabled(false);
    TEST_CHECK(!horizontal.enabled() && !horizontal.hovered() && !horizontal.focused());
    input.keyEvent(XKB_KEY_Return, 0, 0, true);
    TEST_CHECK(!input.pointerButton(52, 52, BTN_LEFT, true, 4, 3, false));
    TEST_CHECK(!horizontal.checked() && changes == 3);

    input.setSceneRoot(&radial);
    const auto& radialHousing = static_cast<RectNode&>(*radial.children()[0]);
    TEST_CHECK(input.pointerButton(52, 52, BTN_LEFT, true, 5, 4, false));
    TEST_CHECK(input.pointerButton(52, 52, BTN_LEFT, false, 6, 5, false));
    TEST_CHECK(radial.focused() && radialHousing.style().borderWidth == Style::focusRingWidth);
    input.setSceneRoot(nullptr);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    checkContours();
    checkControl();
  });
}
