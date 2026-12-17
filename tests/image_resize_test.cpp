#include "render/core/image_resize.h"
#include "tests/test_check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace {
  void
  checkBytesNear(std::span<const std::uint8_t> actual, std::span<const std::uint8_t> expected) {
    TEST_CHECK(actual.size() == expected.size());
    for (std::size_t i = 0; i < actual.size(); ++i) {
      const int difference = static_cast<int>(actual[i]) - static_cast<int>(expected[i]);
      TEST_CHECK(difference >= -1 && difference <= 1);
    }
  }

  void opaqueChannelLayoutsAndFiltering() {
    // Odd-width tightly packed rows exercise channel selection without row padding.
    constexpr int width = 5;
    constexpr int height = 3;
    std::array<std::uint8_t, width * height * 4> rgba{};
    std::array<std::uint8_t, width * height * 4> rgbx{};
    std::array<std::uint8_t, width * height * 4> bgrx{};
    for (std::size_t i = 0; i < rgba.size() / 4; ++i) {
      const auto red = static_cast<std::uint8_t>((i * 31) % 256);
      const auto green = static_cast<std::uint8_t>((i * 67 + 13) % 256);
      const auto blue = static_cast<std::uint8_t>((i * 101 + 29) % 256);
      rgba[i * 4] = rgbx[i * 4] = red;
      rgba[i * 4 + 1] = rgbx[i * 4 + 1] = green;
      rgba[i * 4 + 2] = rgbx[i * 4 + 2] = blue;
      rgba[i * 4 + 3] = 255;
      rgbx[i * 4 + 3] = static_cast<std::uint8_t>(i * 17);
      bgrx[i * 4] = blue;
      bgrx[i * 4 + 1] = green;
      bgrx[i * 4 + 2] = red;
      bgrx[i * 4 + 3] = static_cast<std::uint8_t>(255 - i * 11);
    }

    constexpr std::array targets{
        ImageExtent{5, 3},
        ImageExtent{2, 1},
        ImageExtent{1, 3},
        ImageExtent{5, 1},
        ImageExtent{9, 7}
    };
    for (const auto target : targets) {
      const auto reference = resizeToRgba(
          rgba.data(),
          width,
          height,
          ResizeSourceLayout::Rgba,
          target.width,
          target.height
      );
      const auto fromRgbx = resizeToRgba(
          rgbx.data(),
          width,
          height,
          ResizeSourceLayout::Rgbx,
          target.width,
          target.height
      );
      const auto fromBgrx = resizeToRgba(
          bgrx.data(),
          width,
          height,
          ResizeSourceLayout::Bgrx,
          target.width,
          target.height
      );
      TEST_CHECK(reference.size() == static_cast<std::size_t>(target.width * target.height * 4));
      checkBytesNear(fromRgbx, reference);
      checkBytesNear(fromBgrx, reference);
      for (std::size_t i = 3; i < fromRgbx.size(); i += 4) {
        TEST_CHECK(fromRgbx[i] == 255 && fromBgrx[i] == 255);
      }
    }

    const std::array<std::uint8_t, 4> pixel{23, 127, 231, 255};
    const auto enlarged = resizeToRgba(pixel.data(), 1, 1, ResizeSourceLayout::Rgba, 3, 2);
    const std::array<std::uint8_t, 4> expected{23, 127, 231, 255};
    TEST_CHECK(enlarged.size() == 24);
    for (std::size_t i = 0; i < enlarged.size(); i += 4) {
      checkBytesNear(std::span(enlarged).subspan(i, 4), expected);
    }

    const std::array<std::uint8_t, 8> blackWhite{0, 0, 0, 255, 255, 255, 255, 255};
    const auto average = resizeToRgba(blackWhite.data(), 2, 1, ResizeSourceLayout::Rgba, 1, 1);
    // sRGB-aware filtering averages black and white to about 187, not 128.
    TEST_CHECK(average.size() == 4 && average[0] >= 185 && average[0] <= 190);
    TEST_CHECK(average[0] == average[1] && average[1] == average[2] && average[3] == 255);
  }

  void preserveAlphaAndPremultipliedLayouts() {
    const std::array<std::uint8_t, 8> transparentRedBlue{255, 0, 0, 0, 0, 0, 255, 255};
    const auto resized =
        resizeToRgba(transparentRedBlue.data(), 2, 1, ResizeSourceLayout::Rgba, 1, 1);
    // Alpha-weighted filtering avoids a transparent red edge tinting the visible blue pixel.
    TEST_CHECK(
        resized.size() == 4
        && resized[0] < 5
        && resized[1] == 0
        && resized[2] > 250
        && resized[3] >= 125
        && resized[3] <= 130
    );
    checkBytesNear(
        resizeToRgba(transparentRedBlue.data(), 2, 1, ResizeSourceLayout::Rgba, 2, 1),
        transparentRedBlue
    );

    const std::array<std::uint8_t, 8> rgbaPm{0, 0, 0, 0, 0, 0, 255, 255};
    const std::array<std::uint8_t, 8> bgraPm{0, 0, 0, 0, 255, 0, 0, 255};
    checkBytesNear(
        resizeToRgba(rgbaPm.data(), 2, 1, ResizeSourceLayout::RgbaPremultiplied, 1, 1),
        resized
    );
    checkBytesNear(
        resizeToRgba(bgraPm.data(), 2, 1, ResizeSourceLayout::BgraPremultiplied, 1, 1),
        resized
    );

    const std::array<std::uint8_t, 4> translucent{32, 64, 96, 128};
    const std::array<std::uint8_t, 4> translucentBgra{96, 64, 32, 128};
    const std::array<std::uint8_t, 4> straight{64, 128, 191, 128};
    checkBytesNear(
        resizeToRgba(translucent.data(), 1, 1, ResizeSourceLayout::RgbaPremultiplied, 1, 1),
        straight
    );
    checkBytesNear(
        resizeToRgba(translucentBgra.data(), 1, 1, ResizeSourceLayout::BgraPremultiplied, 1, 1),
        straight
    );
  }

  void fitWithinBoundsAndRejectInvalidExtents() {
    TEST_CHECK(fitImageWithin(400, 200, 100, 100).width == 100);
    TEST_CHECK(fitImageWithin(400, 200, 100, 100).height == 50);
    TEST_CHECK(fitImageWithin(100, 200, 100, 100).width == 50);
    TEST_CHECK(fitImageWithin(100, 200, 100, 100).height == 100);
    TEST_CHECK(fitImageWithin(3, 2, 20, 20).width == 3);
    TEST_CHECK(fitImageWithin(3, 2, 20, 20).height == 2);
    TEST_CHECK(fitImageWithin(0, 2, 20, 20).width == 0);

    const std::array<std::uint8_t, 4> pixel{1, 2, 3, 255};
    TEST_CHECK(resizeToRgba(nullptr, 1, 1, ResizeSourceLayout::Rgba, 1, 1).empty());
    constexpr std::array invalid{
        std::array{0, 1, 1, 1},
        std::array{1, -1, 1, 1},
        std::array{1, 1, 0, 1},
        std::array{1, 1, 1, -1}
    };
    for (const auto extent : invalid) {
      TEST_CHECK(resizeToRgba(
                     pixel.data(),
                     extent[0],
                     extent[1],
                     ResizeSourceLayout::Rgba,
                     extent[2],
                     extent[3]
      )
                     .empty());
    }
  }

  void lanczos2DownscalePreservesSharpEdgesWithBoundedRinging() {
    constexpr int srcSize = 512;
    constexpr int dstSize = 22;
    std::vector<std::uint8_t> step(static_cast<std::size_t>(srcSize) * srcSize * 4U, 255);
    for (int y = 0; y < srcSize; ++y) {
      for (int x = 0; x < srcSize; ++x) {
        const std::uint8_t v = x < srcSize / 2 ? 30 : 230;
        const std::size_t idx = (static_cast<std::size_t>(y) * srcSize + x) * 4U;
        step[idx + 0] = v;
        step[idx + 1] = v;
        step[idx + 2] = v;
        step[idx + 3] = 255;
      }
    }

    const auto downscaled =
        resizeToRgba(step.data(), srcSize, srcSize, ResizeSourceLayout::Rgba, dstSize, dstSize);
    TEST_CHECK(downscaled.size() == static_cast<std::size_t>(dstSize * dstSize * 4));

    int minVal = 255;
    int maxVal = 0;
    int maxSlope = 0;
    for (int x = 0; x < dstSize; ++x) {
      const int v = downscaled[(5 * dstSize + x) * 4];
      minVal = std::min(minVal, v);
      maxVal = std::max(maxVal, v);
      if (x > 0) {
        maxSlope = std::max(maxSlope, std::abs(v - downscaled[(5 * dstSize + x - 1) * 4]));
      }
    }
    // Lanczos-2 preserves sharper edge slope (>= 135) than Mitchell (~125) while keeping
    // dark-side sRGB overshoot well below Lanczos-3's full-range clipping.
    TEST_CHECK(maxSlope >= 135);
    TEST_CHECK(minVal >= 10 && maxVal <= 235);
  }
} // namespace

int main() {
  return nythera::test::runTest([] {
    opaqueChannelLayoutsAndFiltering();
    preserveAlphaAndPremultipliedLayouts();
    fitWithinBoundsAndRejectInvalidExtents();
    lanczos2DownscalePreservesSharpEdgesWithBoundedRinging();
  });
}
