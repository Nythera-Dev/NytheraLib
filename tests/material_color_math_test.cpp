#include "cpp/contrast/contrast.h"
#include "cpp/dynamiccolor/dynamic_color.h"
#include "cpp/quantize/wsmeans.h"
#include "theme/palette_generator.h"
#include "theme/scheme.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <print>
#include <vector>

namespace {

  namespace mcu = material_color_utilities;

  bool expect(bool condition, const char* description) {
    if (!condition) {
      std::println(stderr, "material_color_math_test: {}", description);
    }
    return condition;
  }

  bool checkContrastTones() {
    constexpr double background = 50.0;
    constexpr double ratio = 4.0;
    const double lighter = mcu::Lighter(background, ratio);
    const double darker = mcu::Darker(background, ratio);
    bool ok = expect(
        lighter > background && lighter <= 100.0 && mcu::RatioOfTones(lighter, background) >= ratio,
        "lighter tone should reach the requested contrast"
    );
    ok = expect(
             darker >= 0.0 && darker < background && mcu::RatioOfTones(darker, background) >= ratio,
             "darker tone should reach the requested contrast"
         )
        && ok;
    ok = expect(
             mcu::Lighter(background, 7.0) == -1.0 && mcu::Darker(background, 7.0) == -1.0,
             "unreachable contrast should return the sentinel in both directions"
         )
        && ok;

    // Neither endpoint reaches 7:1 here. The difference between their achievable ratios
    // crosses the 0.1 tolerance between these backgrounds.
    ok = expect(
             mcu::ForegroundTone(49.6, 7.0) == 100.0,
             "within the contrast tolerance, keep the preferred light foreground"
         )
        && ok;
    return expect(
               mcu::ForegroundTone(49.7, 7.0) == 0.0,
               "outside the contrast tolerance, choose the higher-contrast dark foreground"
           )
        && ok;
  }

  bool checkSecondaryContainerChroma() {
    using namespace nythera::theme;
    std::vector<uint8_t> blue(112U * 112U * 3U);
    for (std::size_t i = 2; i < blue.size(); i += 3) {
      blue[i] = 255;
    }
    const auto palette = generateMaterial(blue, Scheme::Content);
    // This seed distinguishes the sub-unit chroma search from integer truncation.
    return expect(
        palette.light.at("secondary_container") == 0xff8d94feU
            && palette.light.at("on_secondary_container") == 0xff1f258dU,
        "light Content should use the corrected secondary container pair"
    );
  }

  bool checkQuantizerReassignment() {
    const std::vector<mcu::Argb> pixels{
        0xff555555U,
        0xff6f6f6fU,
        0xff555555U,
        0xff606060U,
        0xff7c7c7cU,
        0xff848484U,
        0xff6d6d6dU,
        0xff5d5d5dU,
    };
    const auto result = mcu::QuantizeWsmeans(pixels, {pixels[0], pixels[1]}, 2);
    // The fractional improvement above 3 Delta E must survive the move threshold.
    const std::map<mcu::Argb, uint32_t> expected{{0xff5a5a5aU, 4}, {0xff777777U, 4}};
    return expect(
        result.color_to_count == expected,
        "Wsmeans should reassign near-threshold pixels to the closer cluster"
    );
  }

} // namespace

int main() {
  bool ok = checkContrastTones();
  ok = checkSecondaryContainerChroma() && ok;
  ok = checkQuantizerReassignment() && ok;
  return ok ? 0 : 1;
}
