#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <span>
#include <vector>

namespace nythera::audio {
  inline constexpr float kSpectrumMaxLevel = 0.9F;
  inline constexpr int kSpectrumReferenceFftSize = 4096;

  class SpectrumTransform {
  public:
    void process(std::span<const float, kSpectrumReferenceFftSize> samples, std::size_t first = 0);
    [[nodiscard]] float magnitude(int bin) const;

  private:
    std::array<std::complex<float>, kSpectrumReferenceFftSize> m_fft{};
  };

  // Log-spaced frequencies expressed in bins of the input FFT.
  void spectrumBandBins(
      std::span<float> positions,
      int fftSize,
      int sampleRate,
      float lowHz,
      float highHz
  );

  // Read linear magnitudes at fractional FFT bins; the source supplies the units
  // above (and may omit Nyquist).
  template <typename ReadMagnitude>
  void sampleSpectrumMagnitude(
      std::span<float> bands,
      std::span<const float> positions,
      int lastBin,
      ReadMagnitude readMagnitude
  ) {
    for (std::size_t i = 0; i < bands.size(); ++i) {
      const float position = positions[i];
      const int low = std::clamp(static_cast<int>(std::floor(position)), 1, lastBin);
      const int high = std::min(low + 1, lastBin);
      const float fraction = std::clamp(position - static_cast<float>(low), 0.0F, 1.0F);
      const float from = readMagnitude(low);
      const float to = readMagnitude(high);
      bands[i] = from + (to - from) * fraction;
    }
  }

  class SpectrumResponse {
  public:
    // Input is linear FFT magnitude on the scale of the reference Hann window.
    // Replaces magnitudes with compressed, gain-adjusted levels and reports silence.
    bool process(std::span<float> bands, float noiseReduction);
    void reset(float sensitivity) noexcept;
    [[nodiscard]] float sensitivity() const noexcept { return m_sensitivity; }

  private:
    float m_sensitivity = 1.0F;
    bool m_sensInit = true;
  };

  class SpectrumBandView {
  public:
    void configure(int analysisBandCount, int viewBandCount, bool resetValues);
    void reset(bool clearValues = true);
    bool process(
        std::span<const float> analysis,
        int frameRate,
        float noiseReduction,
        bool spatialSmoothing
    );

    [[nodiscard]] const std::vector<float>& values() const noexcept { return m_values; }

  private:
    std::vector<int> m_analysisBandLow;
    std::vector<int> m_analysisBandHigh;
    std::vector<float> m_values;
    std::vector<float> m_workBands;
    std::vector<float> m_prevBands;
    std::vector<float> m_peak;
    std::vector<float> m_fall;
    std::vector<float> m_memory;
  };
} // namespace nythera::audio
