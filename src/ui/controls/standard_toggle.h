#pragma once

#include "ui/controls/flex.h"
#include "ui/signal.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

class InputArea;
class Label;
class StandardToggleVisual;

enum class StandardToggleVariant : std::uint8_t {
  Horizontal,
  Radial,
};

enum class StandardToggleSize : std::uint8_t {
  Compact,
  Standard,
};

// A switch and optional caption with a shared pointer target and keyboard focus stop.
class StandardToggle final : public Flex {
public:
  explicit StandardToggle(
      StandardToggleVariant variant = StandardToggleVariant::Horizontal,
      StandardToggleSize size = StandardToggleSize::Standard
  );

  void setLabel(std::string_view text);
  void setChecked(bool checked);
  void setCheckedImmediate(bool checked);
  void setEnabled(bool enabled);
  void setOnChange(std::function<void(bool)> callback);
  void setTabFocusKey(std::string key);
  void setTooltip(std::string text);
  void setRetainsFocusOnPointerRelease(bool retain);
  void setAnimationManager(AnimationManager* manager) override;

  [[nodiscard]] StandardToggleVariant variant() const noexcept { return m_variant; }
  [[nodiscard]] bool checked() const noexcept { return m_checked; }

private:
  void doLayout(Renderer& renderer) override;
  void doArrange(Renderer& renderer, const LayoutRect& rect) override;
  void updateStyle();
  void stopAnimation();
  void activate();

  StandardToggleVisual* m_visual = nullptr;
  Label* m_label = nullptr;
  InputArea* m_input = nullptr;
  StandardToggleVariant m_variant;
  bool m_checked = false;
  bool m_pointerFocus = false;
  float m_progress = 0.0F;
  std::uint32_t m_animation = 0;
  std::function<void(bool)> m_onChange;
  Signal<>::ScopedConnection m_paletteConnection;
};
