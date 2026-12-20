#include "core/audio/spectrum_response.h"
#include "test_check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace {

  void contiguousAndRingPcmProduceTheSameSpectrum() {
    using namespace nythera::audio;
    constexpr int toneBin = 9;
    std::array<float, kSpectrumReferenceFftSize> pcm{};
    for (std::size_t i = 0; i < pcm.size(); ++i) {
      const auto phase = 2.0 * std::numbers::pi * toneBin * static_cast<double>(i) / pcm.size();
      pcm[i] = static_cast<float>(std::sin(phase));
    }
    SpectrumTransform transform;
    transform.process(pcm);
    const float tone = transform.magnitude(toneBin);
    TEST_CHECK(tone > 1000.0F);
    TEST_CHECK(transform.magnitude(toneBin + 4) < 0.1F);
    constexpr std::size_t start = 271;
    std::ranges::rotate(pcm, pcm.end() - start);
    transform.process(pcm, start);
    TEST_CHECK(transform.magnitude(toneBin) == tone);
  }

  void logarithmicMappingUsesInputFftResolution() {
    std::array<float, 4> bins{};
    nythera::audio::spectrumBandBins(bins, 512, 8000, 100.0F, 800.0F);
    constexpr std::array expected{6.4F, 12.8F, 25.6F, 51.2F};
    for (std::size_t index = 0; index < bins.size(); ++index) {
      TEST_CHECK(std::fabs(bins[index] - expected[index]) < 0.001F);
    }

    nythera::audio::spectrumBandBins(bins, 512, 8000, 1.0F, 12000.0F);
    TEST_CHECK(bins.front() == 1.0F);
    TEST_CHECK(bins.back() == 256.0F);
    // Keep the original monitor analyser's integer Nyquist cutoff.
    nythera::audio::spectrumBandBins(bins, 512, 11025, 1.0F, 12000.0F);
    TEST_CHECK(std::fabs(bins.back() - 5512.0F * 512.0F / 11025.0F) < 0.001F);
  }

  void adaptiveGainPreservesSilenceAndContrast() {
    nythera::audio::SpectrumResponse response;
    response.reset(0.01F);
    std::array quiet{0.0F, 0.1F, 0.0F};
    TEST_CHECK(response.process(quiet, 0.77F));
    TEST_CHECK(std::ranges::all_of(quiet, [](float level) { return level == 0.0F; }));

    constexpr std::array recording{0.0F, 18.0F, 3.0F};
    auto levels = recording;
    TEST_CHECK(!response.process(levels, 0.77F));
    const float firstPeak = levels[1];
    for (int frame = 0; frame < 120; ++frame) {
      levels = recording;
      TEST_CHECK(!response.process(levels, 0.77F));
    }
    TEST_CHECK(levels[1] > firstPeak);
    TEST_CHECK(levels[1] <= nythera::audio::kSpectrumMaxLevel);
    TEST_CHECK(levels[0] == 0.0F);
    TEST_CHECK(levels[1] > levels[2] && levels[2] > 0.0F);

    response.reset(0.01F);
    levels = recording;
    TEST_CHECK(!response.process(levels, 0.77F));
    TEST_CHECK(levels[1] == firstPeak);
  }

  void bandViewsKeepOrSpreadEnergyByConsumer() {
    constexpr std::array analysis{0.0F, 0.8F, 0.0F, 0.0F, 0.0F, 0.45F};
    nythera::audio::SpectrumBandView view;
    view.configure(static_cast<int>(analysis.size()), 3, true);
    TEST_CHECK(view.process(analysis, 60, 0.77F, false));
    const auto& projected = view.values();
    TEST_CHECK(projected[0] > projected[2] && projected[2] > 0.0F);
    TEST_CHECK(projected[1] == 0.0F);

    view.reset();
    TEST_CHECK(std::ranges::all_of(projected, [](float level) { return level == 0.0F; }));
    TEST_CHECK(view.process(analysis, 60, 0.77F, true));
    TEST_CHECK(projected[1] > 0.0F);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    contiguousAndRingPcmProduceTheSameSpectrum();
    logarithmicMappingUsesInputFftResolution();
    adaptiveGainPreservesSilenceAndContrast();
    bandViewsKeepOrSpreadEnergyByConsumer();
  });
}
