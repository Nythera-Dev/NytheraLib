#pragma once

#include "render/core/color.h"
#include "render/core/texture_handle.h"
#include "render/scene/custom_draw_node.h"

#include <cstdint>
#include <span>
#include <vector>

class TextureManager;

// A stationary, mirrored time envelope. Input RMS bins are linear unsigned amplitudes
// (0 = silence, 65535 = full scale). The caller owns the timeline and interaction.
class Waveform final : public CustomDrawNode {
public:
  enum class Presentation : std::uint8_t { Continuous, Bars };

  Waveform();
  ~Waveform() override;

  // Preserve the symbol used by earlier Dev binaries during a shared install.
  void setPeaks(std::span<const std::uint16_t> peaks);
  void setAmplitudes(std::span<const std::uint16_t> amplitudes);
  void setDisplayGain(float gain);
  void setPresentation(Presentation presentation);
  [[nodiscard]] Presentation presentation() const noexcept;
  void setProgress(float progress);
  void setColors(Color muted, Color played);
  void setReversed(bool reversed);
  void draw(RenderBackend& backend, const CustomDrawContext& context) const override;

private:
  void doInvalidateGpuResources(Renderer&) override;
  void releaseMask() const;
  bool prepareMask(RenderBackend& backend, const CustomDrawContext& context) const;

  std::vector<std::uint16_t> m_amplitudes;
  float m_gain = 1.0F;
  float m_progress = 0.0F;
  Color m_muted{};
  Color m_played{};
  bool m_reversed = false;
  mutable bool m_maskDirty = true;
  Presentation m_presentation = Presentation::Continuous;
  mutable std::uint16_t m_maskBarCount = 0;
  mutable TextureManager* m_textures = nullptr;
  mutable TextureHandle m_mask;
};
