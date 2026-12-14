#pragma once

#include "render/core/texture_handle.h"
#include "render/scene/node.h"

class TextureManager;

class StandardToggleVisual final : public Node {
public:
  StandardToggleVisual(bool horizontal, LayoutSize size);
  ~StandardToggleVisual() override;

  void setAppearance(float progress, bool showFocus);
  void refreshPalette();
  [[nodiscard]] TextureId textureForDraw(TextureManager& textures, float renderScale) const;

private:
  void doInvalidateGpuResources(Renderer& renderer) override;
  [[nodiscard]] LayoutSize
  doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
  [[nodiscard]] bool rasterize(int width, int height) const;

  const bool m_horizontal;
  const LayoutSize m_preferredSize;
  float m_progress = 0.0F;
  bool m_showFocus = false;
  mutable bool m_dirty = true;
  mutable TextureManager* m_textures = nullptr;
  mutable TextureHandle m_texture;
  mutable std::vector<std::uint8_t> m_pixels;
};
