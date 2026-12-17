#include "render/backend/render_backend.h"
#include "render/core/async_texture_cache.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "tests/test_check.h"
#include "ui/controls/icon_presentation.h"

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

  class StubTextureManager final : public TextureManager {
  public:
    TextureHandle loadFromFile(const std::string&, int, bool) override { return {}; }
    TextureHandle loadFromEncodedBytes(const std::uint8_t*, std::size_t, bool) override {
      return {};
    }
    TextureHandle loadFromRgba(const std::uint8_t*, int w, int h, bool) override {
      return {.id = TextureId{1}, .width = w, .height = h};
    }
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
        TextureHandle&,
        const std::uint8_t*,
        int,
        int,
        TextureDataFormat,
        TextureFilter,
        bool
    ) override {
      return false;
    }
    bool updateSubImage(
        TextureHandle&,
        const std::uint8_t*,
        int,
        int,
        int,
        int,
        TextureDataFormat
    ) override {
      return false;
    }
    void unload(TextureHandle&) override {}
    void cleanup() override {}
    void abandonGpuResources() noexcept override {}
    void probeExtensions() override {}
  };

  class StubRenderer final : public Renderer {
  public:
    explicit StubRenderer(float scale) : m_scale(scale) {}
    void setScale(float scale) { m_scale = scale; }
    void setAsyncCache(AsyncTextureCache* cache) { m_cache = cache; }

    TextMetrics measureText(
        std::string_view,
        float,
        const TextFont&,
        float,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      return {};
    }
    TextMetrics measureFont(float, const TextFont&) override { return {}; }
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
    void measureTextCharSpans(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        std::vector<TextCharSpan>&,
        const TextFont&
    ) override {}
    TextMetrics measureGlyph(char32_t, float) override { return {}; }
    TextureManager& textureManager() override { return m_textures; }
    AsyncTextureCache* asyncTextureCache() noexcept override { return m_cache; }
    float renderScale() const noexcept override { return m_scale; }
    std::uint64_t textMetricsGeneration() const noexcept override { return 1; }

  private:
    float m_scale = 1.0F;
    StubTextureManager m_textures;
    AsyncTextureCache* m_cache = nullptr;
  };

  void originSnappingAcrossScales() {
    for (float scale : {1.0F, 1.25F, 1.5F, 2.0F}) {
      RenderImageDraw draw;
      draw.width = 24.0F;
      draw.height = 24.0F;
      draw.fitMode = RenderImageFitMode::Stretch;
      draw.transform = Mat3::translation(10.37F, 21.81F);
      alignImageDrawToBufferPixels(draw, scale);

      const float px = draw.transform.m[6] * scale;
      const float py = draw.transform.m[7] * scale;
      TEST_CHECK(std::abs(px - std::round(px)) < 1e-4F);
      TEST_CHECK(std::abs(py - std::round(py)) < 1e-4F);
    }
  }

  void containOddDeltaCentersOnWholeBufferPixels() {
    // 22x17 texture inside 22x22 frame at 1.0x -> odd 5px vertical delta would be 2.5px in shader.
    RenderImageDraw draw;
    draw.width = 22.0F;
    draw.height = 22.0F;
    draw.textureWidth = 22.0F;
    draw.textureHeight = 17.0F;
    draw.fitMode = RenderImageFitMode::Contain;
    draw.transform = Mat3::translation(5.2F, 8.7F);
    alignImageDrawToBufferPixels(draw, 1.0F);

    TEST_CHECK(draw.fitMode == RenderImageFitMode::Stretch);
    TEST_CHECK(std::abs(draw.width - 22.0F) < 1e-5F);
    TEST_CHECK(std::abs(draw.height - 17.0F) < 1e-5F);
    TEST_CHECK(std::abs(draw.transform.m[6] - 5.0F) < 1e-5F);
    // origin snapped to 9.0, floor((22 - 17) / 2) = 2 -> y = 11.0
    TEST_CHECK(std::abs(draw.transform.m[7] - 11.0F) < 1e-5F);

    // Fractional scale 1.5x: 20x20 logical = 30x30 buffer px, 30x25 tex -> floor((30-25)/2) = 2 px.
    RenderImageDraw hi;
    hi.width = 20.0F;
    hi.height = 20.0F;
    hi.textureWidth = 30.0F;
    hi.textureHeight = 25.0F;
    hi.fitMode = RenderImageFitMode::Contain;
    hi.transform = Mat3::translation(4.1F, 6.2F);
    alignImageDrawToBufferPixels(hi, 1.5F);
    TEST_CHECK(hi.fitMode == RenderImageFitMode::Stretch);
    const float bw = hi.width * 1.5F;
    const float bh = hi.height * 1.5F;
    const float bx = hi.transform.m[6] * 1.5F;
    const float by = hi.transform.m[7] * 1.5F;
    TEST_CHECK(std::abs(bw - 30.0F) < 1e-4F);
    TEST_CHECK(std::abs(bh - 25.0F) < 1e-4F);
    TEST_CHECK(std::abs(bx - std::round(bx)) < 1e-4F);
    TEST_CHECK(std::abs(by - std::round(by)) < 1e-4F);
  }

  void animationsAndFramedImagesArePreserved() {
    // Scale animation: not unit axis-aligned -> left untouched.
    RenderImageDraw scaled;
    scaled.width = 24.0F;
    scaled.height = 24.0F;
    scaled.textureWidth = 24.0F;
    scaled.textureHeight = 18.0F;
    scaled.fitMode = RenderImageFitMode::Contain;
    scaled.transform = Mat3::translation(10.3F, 20.4F) * Mat3::scale(1.15F, 1.15F);
    alignImageDrawToBufferPixels(scaled, 1.0F);
    TEST_CHECK(scaled.fitMode == RenderImageFitMode::Contain);
    TEST_CHECK(std::abs(scaled.transform.m[6] - 10.3F) < 1e-5F);
    TEST_CHECK(std::abs(scaled.transform.m[7] - 20.4F) < 1e-5F);

    // Rotation animation: not unit axis-aligned -> left untouched.
    RenderImageDraw rotated;
    rotated.width = 24.0F;
    rotated.height = 24.0F;
    rotated.fitMode = RenderImageFitMode::Contain;
    rotated.transform = Mat3::translation(10.3F, 20.4F) * Mat3::rotation(0.25F);
    alignImageDrawToBufferPixels(rotated, 1.0F);
    TEST_CHECK(rotated.fitMode == RenderImageFitMode::Contain);
    TEST_CHECK(std::abs(rotated.transform.m[6] - 10.3F) < 1e-5F);

    // Rounded frame / border / scrim: origin snaps, Contain fitMode stays intact.
    RenderImageDraw rounded;
    rounded.width = 24.0F;
    rounded.height = 24.0F;
    rounded.textureWidth = 24.0F;
    rounded.textureHeight = 16.0F;
    rounded.radius = 4.0F;
    rounded.fitMode = RenderImageFitMode::Contain;
    rounded.transform = Mat3::translation(10.3F, 20.4F);
    alignImageDrawToBufferPixels(rounded, 1.0F);
    TEST_CHECK(rounded.fitMode == RenderImageFitMode::Contain);
    TEST_CHECK(std::abs(rounded.transform.m[6] - 10.0F) < 1e-5F);
    TEST_CHECK(std::abs(rounded.transform.m[7] - 20.0F) < 1e-5F);
  }

  void iconPresentationSizesImageBeforeRequestingDecode() {
    const auto tmpRoot =
        std::filesystem::temp_directory_path() / "nythera-icon-presentation-align-test";
    std::error_code ec;
    std::filesystem::remove_all(tmpRoot, ec);
    std::filesystem::create_directories(tmpRoot, ec);
    const auto iconPath = tmpRoot / "custom.svg";
    {
      std::ofstream out(iconPath);
      out << R"(<svg xmlns="http://www.w3.org/2000/svg" width="64" height="64"><rect width="64" height="64" fill="#fff"/></svg>)";
    }

    AsyncTextureCache cache;
    StubRenderer renderer(1.0F);
    renderer.setAsyncCache(&cache);

    IconPresentation icon;
    icon.setGlyphSize(22.4F);
    icon.setThemedIconNames({iconPath.string()});
    icon.measure(renderer);

    // After the first layout pass, the child Image must already have the full 22.4x22.4 size
    // and its cached request must match round(22.4 * 1.0) == 22, not ceil(22.4) == 23.
    const Image* childImage = nullptr;
    for (const auto& child : icon.children()) {
      if (const auto* img = dynamic_cast<const Image*>(child.get());
          img && (img->sourcePath() == iconPath.string())) {
        childImage = img;
        break;
      }
    }
    TEST_CHECK(childImage != nullptr);
    TEST_CHECK(std::abs(childImage->width() - 22.4F) < 1e-4F);
    TEST_CHECK(std::abs(childImage->height() - 22.4F) < 1e-4F);
    TEST_CHECK(!cache.peek(iconPath.string(), 23, false).valid());
    TEST_CHECK(!cache.failed(ImageDecodeRequest{.path = iconPath.string(), .targetSize = 23}));

    std::filesystem::remove_all(tmpRoot, ec);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    originSnappingAcrossScales();
    containOddDeltaCentersOnWholeBufferPixels();
    animationsAndFramedImagesArePreserved();
    iconPresentationSizesImageBeforeRequestingDecode();
  });
}
