#include "core/audio/spectrum_response.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>

namespace nythera::audio {
  namespace {
    void fft(std::complex<float>* data, int n) {
      for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
          j ^= bit;
        }
        j ^= bit;
        if (i < j) {
          std::swap(data[i], data[j]);
        }
      }

      for (int len = 2; len <= n; len <<= 1) {
        const auto angle = -2.0F * std::numbers::pi_v<float> / static_cast<float>(len);
        const std::complex<float> wn(std::cos(angle), std::sin(angle));
        for (int i = 0; i < n; i += len) {
          std::complex<float> w(1.0F, 0.0F);
          const int half = len / 2;
          for (int j = 0; j < half; ++j) {
            const auto u = data[i + j];
            const auto v = data[i + j + half] * w;
            data[i + j] = u + v;
            data[i + j + half] = u - v;
            w *= wn;
          }
        }
      }
    }
  } // namespace

  void SpectrumTransform::process(
      std::span<const float, kSpectrumReferenceFftSize> samples,
      std::size_t first
  ) {
    static const auto window = [] {
      std::array<float, kSpectrumReferenceFftSize> result{};
      for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = 0.5F
            * (1.0F
               - std::cos(
                   2.0F
                   * std::numbers::pi_v<float>
                   * static_cast<float>(i)
                   / static_cast<float>(kSpectrumReferenceFftSize - 1)
               ));
      }
      return result;
    }();
    for (std::size_t i = 0; i < m_fft.size(); ++i) {
      m_fft[i] = {samples[(first + i) % samples.size()] * window[i], 0.0F};
    }
    fft(m_fft.data(), kSpectrumReferenceFftSize);
  }

  float SpectrumTransform::magnitude(int bin) const {
    return std::abs(m_fft[static_cast<std::size_t>(bin)]);
  }

  void spectrumBandBins(
      std::span<float> positions,
      int fftSize,
      int sampleRate,
      float lowHz,
      float highHz
  ) {
    const auto rate = static_cast<float>(sampleRate);
    const float ratio = std::min(highHz, static_cast<float>(sampleRate / 2)) / lowHz;
    const float denominator = static_cast<float>(std::max<std::size_t>(1, positions.size()) - 1);
    for (std::size_t i = 0; i < positions.size(); ++i) {
      const float t = denominator > 0.0F ? static_cast<float>(i) / denominator : 0.0F;
      const float hz = lowHz * std::pow(ratio, t);
      positions[i] = std::clamp(
          hz * static_cast<float>(fftSize) / rate,
          1.0F,
          static_cast<float>(fftSize / 2)
      );
    }
  }

  bool SpectrumResponse::process(std::span<float> bands, float noiseReduction) {
    const float noiseGate =
        noiseReduction * static_cast<float>(kSpectrumReferenceFftSize) * 0.00005F;
    constexpr float kMagnitudeCompression = 0.15F;
    for (auto& band : bands) {
      band = std::max(0.0F, band - noiseGate);
      // Log compression keeps quiet treble visible next to loud bass: a large linear
      // magnitude ratio collapses to a small additive offset, so one band can't crush the rest.
      band = std::log1p(band * kMagnitudeCompression) / kMagnitudeCompression;
      band *= m_sensitivity;
    }

    bool overshoot = false;
    bool silence = true;

    for (auto& band : bands) {
      if (band > kSpectrumMaxLevel) {
        overshoot = true;
        band = kSpectrumMaxLevel;
      }
      if (band > 0.01F) {
        silence = false;
      }
    }

    if (overshoot) {
      m_sensitivity *= 0.98F;
      m_sensInit = false;
    } else if (!silence) {
      m_sensitivity *= 1.001F;
      if (m_sensInit) {
        m_sensitivity *= 1.1F;
      }
    }
    m_sensitivity = std::clamp(m_sensitivity, 0.001F, 30.0F);

    for (auto& band : bands) {
      band = std::clamp(band, 0.0F, kSpectrumMaxLevel);
    }

    return silence;
  }

  void SpectrumResponse::reset(float sensitivity) noexcept {
    m_sensitivity = sensitivity;
    m_sensInit = true;
  }

  void SpectrumBandView::configure(int analysisBandCount, int viewBandCount, bool resetValues) {
    const auto size = static_cast<std::size_t>(viewBandCount);
    m_analysisBandLow.resize(size);
    m_analysisBandHigh.resize(size);
    for (std::int64_t i = 0; i < viewBandCount; ++i) {
      const std::int64_t low = (i * analysisBandCount) / viewBandCount;
      const std::int64_t high =
          ((i + 1) * analysisBandCount + viewBandCount - 1) / viewBandCount - 1;
      const auto index = static_cast<std::size_t>(i);
      m_analysisBandLow[index] = static_cast<int>(low);
      m_analysisBandHigh[index] = static_cast<int>(high);
    }
    if (resetValues || size != m_values.size()) {
      m_values.resize(size);
      reset();
    }
  }

  void SpectrumBandView::reset(bool clearValues) {
    const auto size = m_values.size();
    m_workBands.assign(size, 0.0F);
    m_prevBands.assign(size, 0.0F);
    m_peak.assign(size, 0.0F);
    m_fall.assign(size, 0.0F);
    m_memory.assign(size, 0.0F);
    if (clearValues) {
      std::ranges::fill(m_values, 0.0F);
    }
  }

  bool SpectrumBandView::process(
      std::span<const float> analysis,
      int frameRate,
      float noiseReduction,
      bool spatialSmoothing
  ) {
    // Gravity is tuned for 60 fps; other frame rates rescale it the way cava does.
    const double gravityMod = std::max(
        1.0,
        std::pow(60.0 / static_cast<double>(frameRate), 2.5)
            * 1.54
            / std::max(static_cast<double>(noiseReduction), 0.01)
    );

    auto& bands = m_workBands;
    const auto bandCountSize = m_values.size();
    for (std::size_t i = 0; i < bandCountSize; ++i) {
      float maxBand = 0.0F;
      for (int band = m_analysisBandLow[i]; band <= m_analysisBandHigh[i]; ++band) {
        maxBand = std::max(maxBand, analysis[static_cast<std::size_t>(band)]);
      }
      bands[i] = maxBand;
    }

    for (std::size_t i = 0; i < bandCountSize; ++i) {
      if (bands[i] < m_prevBands[i] && noiseReduction > 0.1F) {
        bands[i] = static_cast<float>(
            static_cast<double>(m_peak[i])
            * (1.0 - static_cast<double>(m_fall[i]) * static_cast<double>(m_fall[i]) * gravityMod)
        );
        bands[i] = std::max(bands[i], 0.0F);
        m_fall[i] += 0.04F;
      } else {
        m_peak[i] = bands[i];
        m_fall[i] = 0.0F;
      }
      m_prevBands[i] = bands[i];

      bands[i] = std::clamp(
          m_memory[i] * noiseReduction + bands[i] * (1.0F - noiseReduction),
          0.0F,
          kSpectrumMaxLevel
      );
      m_memory[i] = bands[i];
    }

    if (spatialSmoothing) {
      constexpr float kMonstercatFactor = 1.5F;
      constexpr float kMinSpread = 0.01F;
      for (std::size_t z = 0; z < bandCountSize; ++z) {
        float spread = bands[z] / kMonstercatFactor;
        for (std::size_t m = z; m > 0 && spread > kMinSpread;) {
          --m;
          bands[m] = std::max(bands[m], spread);
          spread /= kMonstercatFactor;
        }
        spread = bands[z] / kMonstercatFactor;
        for (std::size_t m = z + 1; m < bandCountSize && spread > kMinSpread; ++m) {
          bands[m] = std::max(bands[m], spread);
          spread /= kMonstercatFactor;
        }
      }
    }

    bool changed = false;
    for (std::size_t i = 0; i < bandCountSize; ++i) {
      const float clamped = std::clamp(bands[i], 0.0F, kSpectrumMaxLevel);
      if (m_values[i] != clamped) {
        m_values[i] = clamped;
        changed = true;
      }
    }
    return changed;
  }
} // namespace nythera::audio
