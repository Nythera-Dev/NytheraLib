#include "ui/visuals/audio_visualizer.h"

#include "render/backend/render_backend.h"
#include "render/programs/audio_spectrum_program.h"
#include "render/scene/custom_draw_node.h"
#include "ui/palette.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace {
  class AudioSpectrumStrokeProgram final : public RenderExtension {
  public:
    void destroy() override { program.destroy(); }
    void abandon() noexcept override { program.abandon(); }

    AudioSpectrumProgram program;
  };
} // namespace

class AudioVisualizer::Stroke final : public CustomDrawNode {
public:
  Stroke(const AudioVisualizer& visualizer, const AudioSpectrumStroke& stroke)
      : m_visualizer(visualizer), m_stroke(stroke) {
    setHitTestVisible(false);
  }

  void setPresentation(const AudioSpectrumStroke& stroke) {
    if (m_stroke != stroke) {
      m_stroke = stroke;
      markPaintDirty();
    }
  }

  void setGlow(std::optional<float> intensity) {
    if (m_glow != intensity) {
      m_glow = intensity;
      markPaintDirty();
    }
  }

  void draw(RenderBackend& backend, const CustomDrawContext& context) const override {
    auto style = m_visualizer.style();
    style.color1.a *= context.opacity;
    style.color2.a *= context.opacity;
    auto& program = backend.extension<AudioSpectrumStrokeProgram>().program;
    program.ensureInitialized();
    program.drawStroke(
        context.surfaceWidth,
        context.surfaceHeight,
        context.pixelScaleX,
        context.pixelScaleY,
        m_visualizer.width(),
        m_visualizer.height(),
        style,
        m_visualizer.values(),
        context.transform,
        m_stroke,
        m_glow
    );
  }

private:
  const AudioVisualizer& m_visualizer;
  AudioSpectrumStroke m_stroke;
  std::optional<float> m_glow;
};

AudioVisualizer::AudioVisualizer() : AudioVisualizer(NodeType::AudioSpectrum) {}

AudioVisualizer::AudioVisualizer(const AudioSpectrumStroke& stroke)
    : AudioVisualizer(NodeType::Base) {
  addChild(std::make_unique<Stroke>(*this, stroke));
}

AudioVisualizer::AudioVisualizer(NodeType presentation) : AudioSpectrumNode(presentation) {
  syncPalette();
  m_paletteConn = paletteChanged().connect([this] { syncPalette(); });
}

void AudioVisualizer::setStroke(const AudioSpectrumStroke& stroke) {
  for (const auto& child : children()) {
    if (auto* presentation = dynamic_cast<Stroke*>(child.get())) {
      presentation->setPresentation(stroke);
      return;
    }
  }
}

void AudioVisualizer::setStrokeGlow(std::optional<float> intensity) {
  for (const auto& child : children()) {
    if (auto* presentation = dynamic_cast<Stroke*>(child.get())) {
      presentation->setGlow(intensity);
      return;
    }
  }
}

void AudioVisualizer::clearValues() {
  m_targetValues.clear();
  m_displayValues.clear();
  m_converged = true;
  m_valuesAtRest = true;
  m_newValues = false;
  m_msSinceTick = 0.0F;
  setSpectrumValues(m_displayValues);
}

int AudioVisualizer::requestedBands(int configured) const noexcept {
  return style().wave ? kAudioSpectrumWaveBands : configured;
}

bool AudioVisualizer::setValues(const std::vector<float>& values) {
  if (m_targetValues.size() == values.size()
      && std::equal(values.begin(), values.end(), m_targetValues.begin())) {
    return false;
  }

  m_targetValues = values;
  if (m_displayValues.size() != m_targetValues.size()) {
    m_displayValues.resize(m_targetValues.size(), 0.0F);
  }
  m_converged = false;
  m_newValues = true;
  m_valuesAtRest = std::ranges::all_of(m_targetValues, [](float value) { return value <= 0.0F; });
  setSpectrumValues(m_displayValues);
  return true;
}

bool AudioVisualizer::advance(float deltaMs, bool audioActive) {
  m_msSinceTick += std::max(0.0F, deltaMs);
  const bool settling = m_valuesAtRest && !m_converged;
  if (audioActive && !m_newValues && !settling) {
    return false;
  }
  m_newValues = false;
  tick(m_msSinceTick);
  m_msSinceTick = 0.0F;
  return true;
}

void AudioVisualizer::tick(float deltaMs) {
  if (m_targetValues.empty()) {
    m_converged = true;
    return;
  }
  if (m_displayValues.size() != m_targetValues.size()) {
    m_displayValues.resize(m_targetValues.size(), 0.0F);
  }

  const float alpha =
      m_smoothingTauMs > 0.0F ? 1.0F - std::exp(-std::max(0.0F, deltaMs) / m_smoothingTauMs) : 1.0F;

  constexpr float kEpsilon = 1.0F / 512.0F;
  bool changed = false;
  bool converged = true;
  for (std::size_t i = 0; i < m_targetValues.size(); ++i) {
    const float target = m_targetValues[i];
    float& display = m_displayValues[i];
    const float delta = target - display;
    if (std::fabs(delta) < kEpsilon) {
      if (display != target) {
        display = target;
        changed = true;
      }
      continue;
    }
    display += delta * alpha;
    converged = false;
    changed = true;
  }

  m_converged = converged;
  if (changed) {
    setSpectrumValues(m_displayValues);
  }
}

void AudioVisualizer::setGradient(const ColorSpec& color1, const ColorSpec& color2) {
  m_color1 = color1;
  m_color2 = color2;
  syncPalette();
}

void AudioVisualizer::setGradient(const Color& color1, const Color& color2) {
  setGradient(fixedColorSpec(color1), fixedColorSpec(color2));
}

void AudioVisualizer::setOrientation(AudioSpectrumOrientation orientation) {
  auto next = style();
  next.orientation = orientation;
  setStyle(next);
}

void AudioVisualizer::setMirrored(bool mirrored) {
  auto next = style();
  next.mirrored = mirrored;
  setStyle(next);
}

void AudioVisualizer::setReversed(bool reversed) {
  auto next = style();
  next.reversed = reversed;
  setStyle(next);
}

void AudioVisualizer::setCentered(bool centered) {
  auto next = style();
  next.centered = centered;
  setStyle(next);
}

void AudioVisualizer::setWave(bool wave) {
  auto next = style();
  next.wave = wave;
  setStyle(next);
}

void AudioVisualizer::syncPalette() {
  auto next = style();
  next.color1 = resolveColorSpec(m_color1);
  next.color2 = resolveColorSpec(m_color2);
  setStyle(next);
}

void AudioVisualizer::doLayout(Renderer& /*renderer*/) {}
