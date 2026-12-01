#pragma once

#include "render/core/color.h"
#include "render/core/texture_handle.h"
#include "render/scene/node.h"

#include <cstdint>
#include <vector>

using cairo_t = struct _cairo;
class TextureManager;

namespace awakening {
  // Paints the mark in the source SVG coordinate system. The current source
  // supplies the ink, and progress is the eased value shared with the motion.
  void paintMark(cairo_t* cr, double progress);
} // namespace awakening

class AwakeningGlyphNode final : public Node {
public:
  explicit AwakeningGlyphNode(bool retainSphere);
  ~AwakeningGlyphNode() override;

  void setProgress(float progress);
  void setGlyphSize(float size);
  void setColors(Color accent, Color housing, Color rim);
  [[nodiscard]] TextureId textureForDraw(TextureManager& textures, float renderScale) const;

private:
  void doInvalidateGpuResources(Renderer& renderer) override;
  [[nodiscard]] bool rasterize(int size, double glyphScale) const;

  bool m_retainSphere;
  Color m_accent{};
  Color m_housing{};
  Color m_rim{};
  float m_progress = 0.0F;
  float m_glyphSize = 0.0F;
  mutable bool m_rasterDirty = true;
  mutable double m_rasterGlyphScale = 0.0;
  mutable TextureManager* m_textures = nullptr;
  mutable TextureHandle m_texture;
  mutable std::vector<std::uint8_t> m_pixels;
};
