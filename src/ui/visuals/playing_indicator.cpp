#include "ui/visuals/playing_indicator.h"

#include "render/backend/render_backend.h"

#include <algorithm>
#include <cmath>

namespace {
  constexpr std::array kRestingHeights{0.16F, 0.27F, 0.39F, 0.29F, 0.19F};
  constexpr float kPeakGrowth = 0.80F;
  constexpr float kPeakWeight = 0.70F;
  constexpr float kBaseHeight = 16.0F;
  constexpr float kIndicatorScale = 1.5F;
  constexpr float kRestHeightScale = kBaseHeight * kIndicatorScale * 0.79F;
  constexpr float kPeakRowFraction = 0.75F;
} // namespace

PlayingIndicator::PlayingIndicator()
    : m_barHeights(kRestingHeights),
      m_paletteConnection(paletteChanged().connect([this] { markPaintDirty(); })) {
  setFrameSize(19.0F * kIndicatorScale, kBaseHeight * kIndicatorScale);
  setHitTestVisible(false);
}

void PlayingIndicator::setBands(const std::array<float, 5>& bands) {
  float energy = 0.0F;
  float peakEnergy = 0.0F;
  for (float band : bands) {
    const float level = std::isfinite(band) ? std::clamp(band, 0.0F, 1.0F) : 0.0F;
    const float bandEnergy = level * level;
    energy += bandEnergy;
    peakEnergy = std::max(peakEnergy, bandEnergy);
  }
  // Let strong peaks move the silhouette even when the other bands are quiet.
  const float meanEnergy = energy / static_cast<float>(bands.size());
  setLevel(std::sqrt(std::lerp(meanEnergy, peakEnergy, kPeakWeight)));
}

void PlayingIndicator::setLevel(float level) {
  level = std::isfinite(level) ? std::clamp(level, 0.0F, 1.0F) : 0.0F;
  const float multiplier = 1.0F + kPeakGrowth * level * level;
  auto heights = kRestingHeights;
  for (auto& height : heights) {
    height *= multiplier;
  }
  if (m_barHeights != heights) {
    m_barHeights = heights;
    markPaintDirty();
  }
}

void PlayingIndicator::draw(RenderBackend& backend, const CustomDrawContext& context) const {
  const float pitch =
      std::min(3.4F * kIndicatorScale, context.width / static_cast<float>(m_barHeights.size()));
  const float barWidth = pitch * 0.53F;
  if (barWidth <= 0.0F || context.height <= 0.0F) {
    return;
  }
  constexpr std::size_t centre = kRestingHeights.size() / 2;
  const float halo = pitch * 0.22F;
  const float peakCentreHeight =
      std::min(context.height * kPeakRowFraction, context.height - 2.0F * (halo + 1.5F));
  const float peakHeightScale =
      std::max(kRestHeightScale, peakCentreHeight / kRestingHeights[centre]);
  // Map the existing audio curve onto the row's available height while
  // keeping the resting height and every bar's relative height fixed.
  const float travel = (m_barHeights[centre] / kRestingHeights[centre] - 1.0F) / kPeakGrowth;
  const float heightScale = std::lerp(kRestHeightScale, peakHeightScale, travel);
  const float firstX = (context.width - pitch * static_cast<float>(m_barHeights.size())) * 0.5F
      + (pitch - barWidth) * 0.5F;
  const auto accent = resolveColorSpec(colorSpecFromRole(ColorRole::Primary));
  const auto drawCapsule = [&](float x, float width, float height, Color color, float softness) {
    const float radius = std::min(width, height) * 0.5F;
    backend.drawRect(
        context.surfaceWidth,
        context.surfaceHeight,
        width,
        height,
        RoundedRectStyle{
            .fill = withAlpha(color, color.a * context.opacity),
            .radius = {radius, radius, radius, radius},
            .softness = softness * kIndicatorScale,
        },
        context.transform * Mat3::translation(x, (context.height - height) * 0.5F)
    );
  };
  for (std::size_t i = 0; i < m_barHeights.size(); ++i) {
    const float x = firstX + static_cast<float>(i) * pitch;
    const float level = m_barHeights[i];
    const float barHeight = kRestingHeights[i] * heightScale;
    const auto glow = withAlpha(accent, accent.a * std::lerp(0.13F, 0.28F, level));
    drawCapsule(x - halo, barWidth + 2.0F * halo, barHeight + 2.0F * halo, glow, 1.6F);
    drawCapsule(x, barWidth, barHeight, accent, 1.0F);
  }
}
