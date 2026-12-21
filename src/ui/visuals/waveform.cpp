#include "ui/visuals/waveform.h"

#include "render/backend/render_backend.h"
#include "render/core/texture_manager.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {
  float rmsAt(std::span<const std::uint16_t> amplitudes, std::size_t index, std::size_t count) {
    // On this grid a rendered interval spans amplitudes.size() units and a
    // source interval spans count units. Mean square is weighted by overlap.
    const auto span = amplitudes.size();
    const auto start = index * span;
    const auto end = start + span;
    const auto first = start / count;
    const auto last = (end - 1) / count;
    double energy = 0.0;
    for (auto bin = first; bin <= last; ++bin) {
      const auto overlap = std::min(end, (bin + 1) * count) - std::max(start, bin * count);
      const auto amplitude = static_cast<double>(amplitudes[bin]);
      energy += amplitude * amplitude * static_cast<double>(overlap);
    }
    return static_cast<float>(std::sqrt(energy / static_cast<double>(span)) / 65535.0);
  }

  float verticalCoverage(float top, float mid, float extent) {
    return std::max(0.0F, std::min(top + 1.0F, mid + extent) - std::max(top, mid - extent));
  }

  void rasterBars(
      std::span<std::uint8_t> mask,
      std::size_t columns,
      std::size_t rows,
      std::span<const float> extents
  ) {
    const float mid = static_cast<float>(rows) * 0.5F;
    const float pitch = static_cast<float>(columns) / static_cast<float>(extents.size());
    const float halfWidth = extents.size() == 1 ? pitch * 0.5F : pitch * (5.0F / 12.0F);
    constexpr std::size_t samples = 4;
    for (std::size_t x = 0; x < columns; ++x) {
      // Sample the circular shoulders across a pixel and integrate vertical
      // coverage exactly for each sample to keep short bars and gaps distinct.
      std::array<float, samples> shoulders{};
      for (std::size_t sample = 0; sample < samples; ++sample) {
        const float px = static_cast<float>(x) + (static_cast<float>(sample) + 0.5F) / samples;
        const auto bar = std::min(static_cast<std::size_t>(px / pitch), extents.size() - 1);
        const float distance = std::abs(px - (static_cast<float>(bar) + 0.5F) * pitch);
        if (distance >= halfWidth) {
          continue;
        }
        const float radius = std::min(halfWidth, extents[bar]);
        const float shoulder = std::max(0.0F, distance - (halfWidth - radius));
        shoulders[sample] = extents[bar]
            - radius
            + std::sqrt(std::max(0.0F, radius * radius - shoulder * shoulder));
      }
      for (std::size_t y = 0; y < rows; ++y) {
        float coverage = 0.0F;
        for (const auto extent : shoulders) {
          coverage += verticalCoverage(static_cast<float>(y), mid, extent);
        }
        mask[y * columns + x] = static_cast<std::uint8_t>(std::lround(255.0F * coverage / samples));
      }
    }
  }
} // namespace

Waveform::Waveform() { setHitTestVisible(false); }

Waveform::~Waveform() { releaseMask(); }

void Waveform::setPeaks(std::span<const std::uint16_t> peaks) { setAmplitudes(peaks); }

void Waveform::setAmplitudes(std::span<const std::uint16_t> amplitudes) {
  if (std::ranges::equal(m_amplitudes, amplitudes)) {
    return;
  }
  m_amplitudes.assign(amplitudes.begin(), amplitudes.end());
  m_maskDirty = true;
  markPaintDirty();
}

void Waveform::setDisplayGain(float gain) {
  gain = std::isfinite(gain) ? std::max(0.0F, gain) : 1.0F;
  if (m_gain != gain) {
    m_gain = gain;
    m_maskDirty = true;
    markPaintDirty();
  }
}

void Waveform::setPresentation(Presentation presentation) {
  if (m_presentation != presentation) {
    m_presentation = presentation;
    m_maskDirty = true;
    markPaintDirty();
  }
}

Waveform::Presentation Waveform::presentation() const noexcept { return m_presentation; }

void Waveform::setProgress(float progress) {
  progress = std::isfinite(progress) ? std::clamp(progress, 0.0F, 1.0F) : 0.0F;
  if (m_progress != progress) {
    m_progress = progress;
    markPaintDirty();
  }
}

void Waveform::setColors(Color muted, Color played) {
  if (m_muted != muted || m_played != played) {
    m_muted = muted;
    m_played = played;
    markPaintDirty();
  }
}

void Waveform::setReversed(bool reversed) {
  if (m_reversed != reversed) {
    m_reversed = reversed;
    markPaintDirty();
  }
}

void Waveform::draw(RenderBackend& backend, const CustomDrawContext& context) const {
  if (m_amplitudes.empty()
      || context.width <= 0.0F
      || context.height <= 0.0F
      || !prepareMask(backend, context)) {
    return;
  }

  const auto transform = m_reversed
      ? context.transform * Mat3::translation(context.width, 0.0F) * Mat3::scale(-1.0F, 1.0F)
      : context.transform;
  const auto drawPart = [&](float start, float end, Color color) {
    if (end <= start) {
      return;
    }
    backend.drawGlyph({
        .texture = m_mask.id,
        .surfaceWidth = context.surfaceWidth,
        .surfaceHeight = context.surfaceHeight,
        .width = (end - start) * context.width,
        .height = context.height,
        .u0 = start,
        .u1 = end,
        .opacity = context.opacity,
        .tint = color,
        .tinted = true,
        .transform = transform * Mat3::translation(start * context.width, 0.0F),
    });
  };
  drawPart(0.0F, m_progress, m_played);
  drawPart(m_progress, 1.0F, m_muted);
}

void Waveform::doInvalidateGpuResources(Renderer&) { releaseMask(); }

void Waveform::releaseMask() const {
  if (m_textures) {
    m_textures->unload(m_mask);
    m_textures = nullptr;
  }
}

bool Waveform::prepareMask(RenderBackend& backend, const CustomDrawContext& context) const {
  auto& textures = backend.textureManager();
  if (m_textures != &textures) {
    releaseMask();
    m_textures = &textures;
  }

  // Bound the mask to 2 MiB even in unusually large or deeply scaled surfaces.
  constexpr int maxWidth = 4096;
  constexpr int maxHeight = 512;
  const int textureLimit = std::max(1, backend.maxTextureSize());
  const auto pixels = [textureLimit](float logical, float scale, int limit) {
    return static_cast<int>(std::clamp(
        std::ceil(logical * scale),
        1.0F,
        static_cast<float>(std::min(limit, textureLimit))
    ));
  };
  const int width = pixels(context.width, context.pixelScaleX, maxWidth);
  const int height = pixels(context.height, context.pixelScaleY, maxHeight);
  constexpr float barPitch = 3.5F;
  const auto barCount = m_presentation == Presentation::Bars
      ? static_cast<std::uint16_t>(
            std::clamp(std::round(context.width / barPitch), 1.0F, static_cast<float>(width))
        )
      : std::uint16_t{0};
  if (!m_maskDirty
      && m_maskBarCount == barCount
      && m_mask.valid()
      && m_mask.width == width
      && m_mask.height == height) {
    return true;
  }

  const auto columns = static_cast<std::size_t>(width);
  const auto rows = static_cast<std::size_t>(height);
  std::vector<std::uint8_t> mask(columns * rows);
  const float mid = static_cast<float>(height) * 0.5F;
  const auto extentAt = [&](std::size_t index, std::size_t count) {
    return mid * std::min(1.0F, m_gain * rmsAt(m_amplitudes, index, count));
  };
  if (barCount > 0) {
    std::vector<float> extents(barCount);
    for (std::size_t bar = 0; bar < extents.size(); ++bar) {
      extents[bar] = extentAt(bar, extents.size());
    }
    rasterBars(mask, columns, rows, extents);
  } else {
    for (std::size_t x = 0; x < columns; ++x) {
      const float extent = extentAt(x, columns);
      for (std::size_t y = 0; y < rows; ++y) {
        const float coverage = verticalCoverage(static_cast<float>(y), mid, extent);
        mask[y * columns + x] = static_cast<std::uint8_t>(std::lround(255.0F * coverage));
      }
    }
  }
  const bool uploaded =
      textures.replace(m_mask, mask.data(), width, height, TextureDataFormat::Alpha);
  m_maskBarCount = barCount;
  m_maskDirty = !uploaded;
  return uploaded;
}
