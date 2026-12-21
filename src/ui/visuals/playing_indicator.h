#pragma once

#include "render/scene/custom_draw_node.h"
#include "ui/palette.h"

#include <array>

// Compact Spectrum marker for the current item. Supply normalized, smoothed
// band levels from the playback spectrum or zeroes for the resting silhouette.
class PlayingIndicator final : public CustomDrawNode {
public:
  PlayingIndicator();

  void setBands(const std::array<float, 5>& bands);
  void setLevel(float level);
  [[nodiscard]] const std::array<float, 5>& values() const noexcept { return m_barHeights; }
  void draw(RenderBackend& backend, const CustomDrawContext& context) const override;

private:
  std::array<float, 5> m_barHeights;
  Signal<>::ScopedConnection m_paletteConnection;
};
