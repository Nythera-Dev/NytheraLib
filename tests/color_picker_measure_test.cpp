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

  class StubRenderer final : public Renderer {
  public:
    explicit StubRenderer(float scale = 1.0F) : m_scale(scale) {}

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
      const float natural = static_cast<float>(text.size()) * kAdvance;
      float width = natural;
      int lineCount = text.empty() ? 0 : 1;
      if (maxWidth > 0.0F && natural > maxWidth) {
        const float perLine = std::floor(maxWidth / kAdvance) * kAdvance;
        lineCount = perLine > 0.0F ? static_cast<int>(std::ceil(natural / perLine)) : 1;
        if (maxLines > 0) {
          lineCount = std::min(lineCount, maxLines);
        }
        width = maxWidth;
      }
      return TextMetrics{
          .width = width,
          .right = width,
          .bottom = fontSize * static_cast<float>(lineCount),
          .lineCount = lineCount,
      };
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
      return TextMetrics{.width = 16.0F, .right = 16.0F, .bottom = 16.0F};
    }

    TextureManager& textureManager() override { std::abort(); }
    [[nodiscard]] float renderScale() const noexcept override { return m_scale; }

  private:
    float m_scale = 1.0F;
  };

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
