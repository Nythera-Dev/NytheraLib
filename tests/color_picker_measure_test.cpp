#include "picker_test_renderer.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/node.h"
#include "test_isolation.h"
#include "ui/controls/color_picker.h"
#include "ui/controls/image.h"
#include "ui/palette.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string_view>
#include <vector>

namespace {

  using StubRenderer = nythera::test::PickerTestRenderer;

  void measureDoesNotBindTransientRendererOrUploadTextures() {
    ColorPicker picker;
    picker.setFillWidth();
    picker.setAlphaEnabled(true);
    picker.setColor(rgba(0.25F, 0.55F, 0.85F, 0.75F));

    LayoutConstraints constraints;
    constraints.setExactWidth(420.0F);
    LayoutSize measured{};
    {
      auto transientRenderer = std::make_unique<StubRenderer>(1.0F);
      measured = picker.measure(*transientRenderer, constraints);
    }

    TEST_CHECK(measured.width >= 420.0F);
    TEST_CHECK(measured.height > 0.0F);

    // Resizing after the measurement renderer is gone must not dereference a dangling pointer.
    picker.setSize(measured.width, measured.height);
  }

  void rebindRendererClearsTransientBinding() {
    Node root;
    auto imageOwned = std::make_unique<Image>();
    Image* image = static_cast<Image*>(root.addChild(std::move(imageOwned)));

    auto transientRenderer = std::make_unique<StubRenderer>(1.0F);
    image->setSize(40.0F, 20.0F);
    image->layout(*transientRenderer);

    StubRenderer liveRenderer(2.0F);
    root.rebindRenderer(liveRenderer);
    transientRenderer.reset();

    image->setSize(100.0F, 60.0F);
    TEST_CHECK(image->width() == 100.0F);
    TEST_CHECK(image->height() == 60.0F);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    measureDoesNotBindTransientRendererOrUploadTextures();
    rebindRendererClearsTransientBinding();
  });
}
