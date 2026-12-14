#include "render/animation/animation_manager.h"
#include "render/animation/motion_service.h"
#include "render/core/texture_manager.h"
#include "render/render_context.h"
#include "render/render_target.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/standard_toggle_visual.h"
#include "test_check.h"
#include "ui/controls/standard_toggle.h"
#include "ui/palette.h"

#include <linux/input-event-codes.h>

namespace {
  class RecordingTextures final : public TextureManager {
  public:
    TextureHandle loadFromFile(const std::string&, int, bool) override { return {}; }
    TextureHandle loadFromEncodedBytes(const std::uint8_t*, std::size_t, bool) override {
      return {};
    }
    TextureHandle loadFromRgba(const std::uint8_t*, int, int, bool) override { return {}; }
    TextureHandle
    loadFromRaw(const std::uint8_t*, std::size_t, int, int, int, PixmapFormat, bool) override {
      return {};
    }
    TextureHandle
    loadFromPixels(const std::uint8_t*, int, int, TextureDataFormat, TextureFilter, bool) override {
      return {};
    }
    TextureHandle createEmpty(int, int, TextureDataFormat, TextureFilter) override { return {}; }
    bool replace(
        TextureHandle& handle,
        const std::uint8_t* data,
        int width,
        int height,
        TextureDataFormat format,
        TextureFilter,
        bool
    ) override {
      handle = {.id = TextureId{1}, .width = width, .height = height};
      return updateSubImage(handle, data, 0, 0, width, height, format);
    }
    bool updateSubImage(
        TextureHandle&,
        const std::uint8_t* data,
        int,
        int,
        int width,
        int height,
        TextureDataFormat format
    ) override {
      TEST_CHECK(format == TextureDataFormat::Rgba);
      pixels.assign(data, data + width * height * 4);
      stride = width * 4;
      return true;
    }
    void unload(TextureHandle& handle) override { handle = {}; }
    void cleanup() override {}
    void abandonGpuResources() noexcept override {}
    void probeExtensions() override {}

    bool accented(int x, int y) const {
      const auto i = static_cast<std::size_t>(y * stride + x * 4);
      return pixels.at(i) > pixels.at(i + 1) + 80;
    }

    std::vector<std::uint8_t> pixels;
    int stride = 0;
  };

  void
  checkVariant(Renderer& renderer, RecordingTextures& textures, StandardToggleVariant variant) {
    const bool horizontal = variant == StandardToggleVariant::Horizontal;
    StandardToggle compact(variant, StandardToggleSize::Compact);
    compact.layout(renderer);
    TEST_CHECK(compact.width() == (horizontal ? 40 : 24));
    TEST_CHECK(compact.height() == (horizontal ? 22 : 24));

    AnimationManager animations;
    StandardToggle toggle(variant);
    toggle.setAnimationManager(&animations);
    toggle.layout(renderer);
    TEST_CHECK(toggle.width() == (horizontal ? 66 : 36));
    TEST_CHECK(toggle.height() == (horizontal ? 34 : 36));
    auto& visual = static_cast<StandardToggleVisual&>(*toggle.children()[1]);
    const auto draw = [&] { TEST_CHECK(visual.textureForDraw(textures, 2).valid()); };

    draw();
    const auto off = textures.pixels;
    const int centerY = horizontal ? 34 : 36;
    const int left = horizontal ? 4 : 6;
    const int right = horizontal ? 128 : 66;
    TEST_CHECK(!textures.accented(left, centerY) && !textures.accented(right, centerY));

    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(&toggle);
    TEST_CHECK(dispatcher.cycleTabFocus(false));
    draw();
    TEST_CHECK(textures.pixels != off);
    TEST_CHECK(dispatcher.pointerButton(9, 9, BTN_LEFT, true, 1, 1, false));
    draw();
    TEST_CHECK(textures.pixels == off);

    MotionService::instance().setEnabled(false);
    toggle.setChecked(true);
    draw();
    TEST_CHECK(!animations.hasActive());
    TEST_CHECK(textures.accented(left, centerY) && textures.accented(right, centerY));
    toggle.setChecked(false);
    draw();
    TEST_CHECK(textures.pixels == off);
    MotionService::instance().setEnabled(true);

    visual.setAppearance(.3F, false);
    draw();
    TEST_CHECK(textures.accented(left + 4, centerY - 15));
    TEST_CHECK(textures.accented(left + 4, centerY + 15));
    TEST_CHECK(!textures.accented(right, centerY));
  }
} // namespace

int main() {
  auto colors = palette;
  colors.primary = rgbHex(0xFF0000);
  setPalette(colors);
  RenderContext context;
  ScaledRenderer renderer(context, 1);
  RecordingTextures textures;
  checkVariant(renderer, textures, StandardToggleVariant::Horizontal);
  checkVariant(renderer, textures, StandardToggleVariant::Radial);
}
