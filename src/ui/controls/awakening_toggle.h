#pragma once

#include "render/scene/node.h"
#include "ui/signal.h"

#include <cstdint>
#include <functional>
#include <string>

class AwakeningGlyphNode;
class InputArea;
class RectNode;

enum class AwakeningVariant : std::uint8_t {
  Horizontal,
  Radial,
};

struct AwakeningDimensions {
  float height = 38.4F;
  float travel = 29.6F;    // Horizontal only.
  float glyphSize = 31.2F; // Width of the centered source SVG viewBox.

  bool operator==(const AwakeningDimensions&) const = default;
};

// Nythera's animated glyph switch. Programmatic changes are silent; the
// callback is called only for pointer and keyboard activation.
class AwakeningToggle final : public Node {
public:
  explicit AwakeningToggle(AwakeningVariant variant = AwakeningVariant::Horizontal);

  void setChecked(bool checked);
  void setCheckedImmediate(bool checked);
  void setEnabled(bool enabled);
  void setDimensions(AwakeningDimensions dimensions);
  // Full activation/retraction duration. Zero snaps. Honors global motion settings.
  void setAnimationDuration(float milliseconds);
  void setOnChange(std::function<void(bool)> callback);
  void setTabFocusKey(std::string key);
  void setAnimationManager(AnimationManager* manager) override;

  [[nodiscard]] AwakeningVariant variant() const noexcept { return m_variant; }
  [[nodiscard]] bool checked() const noexcept { return m_checked; }
  [[nodiscard]] bool enabled() const noexcept;
  [[nodiscard]] bool hovered() const noexcept;
  [[nodiscard]] bool focused() const noexcept;
  [[nodiscard]] InputArea* inputArea() const noexcept { return m_input; }

private:
  void doLayout(Renderer& renderer) override;
  LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
  [[nodiscard]] LayoutSize preferredSize() const noexcept;
  void updateGeometry();
  void updateStyle();
  void applyProgress(float progress);
  void stopAnimation();
  void activate();

  RectNode* m_housing = nullptr;
  AwakeningGlyphNode* m_glyph = nullptr;
  InputArea* m_input = nullptr;
  AwakeningVariant m_variant;
  AwakeningDimensions m_dimensions;
  bool m_checked = false;
  float m_duration = 760.0F;
  float m_progress = 0.0F;
  std::uint32_t m_animation = 0;
  std::function<void(bool)> m_onChange;
  Signal<>::ScopedConnection m_paletteConnection;
};
