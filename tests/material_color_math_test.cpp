#include "theme/material/color_utils.h"
#include "theme/material/dynamic_scheme.h"
#include "theme/material/hct.h"
#include "theme/material/quantize_wu.h"
#include "theme/palette_generator.h"
#include "theme/scheme.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <print>
#include <vector>

namespace {

  bool expect(bool condition, const char* description) {
    if (!condition) {
      std::println(stderr, "material_color_math_test: {}", description);
    }
    return condition;
  }

  bool checkSecondaryContainerChroma() {
    using namespace nythera::theme;
    std::vector<uint8_t> blue(112U * 112U * 3U);
    for (std::size_t i = 2; i < blue.size(); i += 3) {
      blue[i] = 255;
    }
    const auto palette = generateMaterial(blue, Scheme::Content);
    // This seed distinguishes the sub-unit chroma search (std::abs(double) fix) from integer
    // truncation.
    return expect(
        palette.light.at("secondary_container") == 0xff8d94feU
            && palette.light.at("on_secondary_container") == 0xff1f258dU,
        "light Content should use the corrected secondary container pair"
    );
  }

  bool checkGeneratedSchemesAndRoles() {
    using namespace nythera::theme;
    std::vector<uint8_t> crimson(112U * 112U * 3U);
    for (std::size_t i = 0; i < crimson.size(); i += 3) {
      crimson[i + 0] = 0xDC;
      crimson[i + 1] = 0x14;
      crimson[i + 2] = 0x3C;
    }
    bool ok = true;
    for (const Scheme scheme :
         {Scheme::TonalSpot,
          Scheme::Content,
          Scheme::FruitSalad,
          Scheme::Rainbow,
          Scheme::Monochrome}) {
      const auto palette = generateMaterial(crimson, scheme);
      ok = expect(
               palette.dark.contains("primary")
                   && palette.light.contains("primary")
                   && palette.dark.contains("tertiary_container")
                   && palette.dark.contains("hover")
                   && palette.light.contains("hover")
                   && palette.dark.at("shadow") == 0xff000000U
                   && palette.light.at("shadow") == 0xff000000U,
               "generated Material palette must contain primary, tertiary_container, hover, and "
               "black shadow"
           )
          && ok;
    }
    return ok;
  }

  bool checkQuantizeWuAndTonalPalette() {
    using namespace nythera::theme::material;
    const std::vector<std::uint32_t> pixels(64, 0xff3a86ffU);
    const auto seeds = quantizeWu(pixels, 16);
    bool ok = expect(
        !seeds.empty() && seeds.front() == 0xff3a86ffU,
        "quantizeWu should return solid seed"
    );
    const auto palette = TonalPalette::fromArgb(0xff3a86ffU);
    ok = expect(
             palette.tone(0.0) == 0xff000000U && palette.tone(100.0) == 0xffffffffU,
             "TonalPalette endpoints should be black and white"
         )
        && ok;
    return ok;
  }

} // namespace

int main() {
  bool ok = checkSecondaryContainerChroma();
  ok = checkGeneratedSchemesAndRoles() && ok;
  ok = checkQuantizeWuAndTonalPalette() && ok;
  return ok ? 0 : 1;
}
