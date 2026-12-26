#include "ui/controls/awakening_toggle.h"

#include "core/input/key_symbols.h"
#include "core/input/keybind_matcher.h"
#include "render/animation/animation_manager.h"
#include "render/scene/awakening_glyph_node.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/rect_node.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <utility>

namespace {
  class AwakeningInputArea final : public InputArea {
  public:
    bool pointerFocus = false;
  };
} // namespace

AwakeningToggle::AwakeningToggle(AwakeningVariant variant)
    : Node(NodeType::Base), m_variant(variant) {
  const bool horizontal = variant == AwakeningVariant::Horizontal;
  if (horizontal) {
    m_duration = 350.0F;
  }
  auto housing = std::make_unique<RectNode>();
  housing->setHitTestVisible(false);
  m_housing = housing.get();
  addChild(std::move(housing));

  auto glyph = std::make_unique<AwakeningGlyphNode>(horizontal);
  m_glyph = glyph.get();
  addChild(std::move(glyph));

  auto input = std::make_unique<AwakeningInputArea>();
  auto* area = input.get();
  m_input = area;
  input->setFocusable(true);
  input->setTabStop(true);
  input->setRetainsFocusOnPointerRelease(true);
  if (horizontal) {
    input->setOnPress([this, area](const InputArea::PointerData& pointer) {
      if (pointer.pressed) {
        area->pointerFocus = true;
        updateStyle();
      }
    });
  } else {
    input->setHitShape(InputArea::HitShape::Circle);
  }
  input->setOnEnter([this](const auto&) { updateStyle(); });
  input->setOnLeave([this] { updateStyle(); });
  input->setOnFocusGain([this, area] {
    area->pointerFocus = !InputDispatcher::keyboardModality();
    updateStyle();
  });
  input->setOnFocusLoss([this] { updateStyle(); });
  input->setOnKeyboardModalityChange([this, area] {
    area->pointerFocus = !InputDispatcher::keyboardModality();
    updateStyle();
  });
  input->setOnClick([this](const auto&) { activate(); });
  input->setOnKeyDown([this, area](const InputArea::KeyData& key) {
    if (key.pressed
        && !key.repeat
        && !key.preedit
        && ((key.modifiers == 0 && KeySymbol::isEnterOrSpace(key.sym))
            || KeybindMatcher::matches(KeybindAction::Validate, key.sym, key.modifiers))) {
      if (area->pointerFocus) {
        area->pointerFocus = false;
        updateStyle();
      }
      activate();
    }
  });
  addChild(std::move(input));

  const auto size = preferredSize();
  setSize(size.width, size.height);
  updateGeometry();
  m_paletteConnection = paletteChanged().connect([this] { updateStyle(); });
}

void AwakeningToggle::setChecked(bool checked) {
  if (m_checked == checked) {
    return;
  }
  m_checked = checked;
  stopAnimation();

  const float target = checked ? 1.0F : 0.0F;
  if (auto* manager = animationManager(); manager != nullptr) {
    // Animate the raw phase at a constant speed. The same smoothstep maps
    // movement, rotation and contours in either direction, including reversal.
    m_animation = manager->animate(
        m_progress,
        target,
        m_duration * std::abs(target - m_progress),
        Easing::Linear,
        [this](float progress) { applyProgress(progress); },
        {},
        this
    );
    markPaintDirty();
  } else {
    applyProgress(target);
  }
}

void AwakeningToggle::setCheckedImmediate(bool checked) {
  m_checked = checked;
  stopAnimation();
  applyProgress(checked ? 1.0F : 0.0F);
}

void AwakeningToggle::setEnabled(bool enabled) {
  if (m_input->enabled() != enabled) {
    m_input->setEnabled(enabled);
    updateStyle();
  }
}

void AwakeningToggle::setDimensions(AwakeningDimensions dimensions) {
  if (!std::isfinite(dimensions.height)
      || !std::isfinite(dimensions.travel)
      || !std::isfinite(dimensions.glyphSize)) {
    return;
  }
  dimensions.height = std::max(1.0F, dimensions.height);
  dimensions.travel = std::max(0.0F, dimensions.travel);
  dimensions.glyphSize = std::max(1.0F, dimensions.glyphSize);
  if (m_variant == AwakeningVariant::Radial) {
    dimensions.glyphSize = std::min(dimensions.glyphSize, dimensions.height);
  }
  if (m_dimensions != dimensions) {
    const bool assignedByLayout = sizeAssignedByLayout();
    m_dimensions = dimensions;
    if (!assignedByLayout) {
      const auto size = preferredSize();
      setSize(size.width, size.height);
      updateGeometry();
    }
    markLayoutDirty();
  }
}

void AwakeningToggle::setAnimationDuration(float milliseconds) {
  if (std::isfinite(milliseconds)) {
    m_duration = std::max(0.0F, milliseconds);
    if (m_duration == 0.0F) {
      setCheckedImmediate(m_checked);
    }
  }
}

void AwakeningToggle::setOnChange(std::function<void(bool)> callback) {
  m_onChange = std::move(callback);
}

void AwakeningToggle::setTabFocusKey(std::string key) { m_input->setTabFocusKey(std::move(key)); }

void AwakeningToggle::setAnimationManager(AnimationManager* manager) {
  if (manager == animationManager()) {
    return;
  }
  stopAnimation();
  Node::setAnimationManager(manager);
  applyProgress(m_checked ? 1.0F : 0.0F);
}

bool AwakeningToggle::enabled() const noexcept { return m_input->enabled(); }
bool AwakeningToggle::hovered() const noexcept { return enabled() && m_input->hovered(); }
bool AwakeningToggle::focused() const noexcept { return enabled() && m_input->focused(); }

void AwakeningToggle::doLayout(Renderer& renderer) {
  updateGeometry();
  Node::doLayout(renderer);
}

LayoutSize
AwakeningToggle::doMeasure(Renderer& /*renderer*/, const LayoutConstraints& constraints) {
  return constraints.constrain(preferredSize());
}

LayoutSize AwakeningToggle::preferredSize() const noexcept {
  const float travel = m_variant == AwakeningVariant::Horizontal ? m_dimensions.travel : 0.0F;
  return {.width = m_dimensions.height + travel, .height = m_dimensions.height};
}

void AwakeningToggle::updateGeometry() {
  const float diameter = std::min(width(), height());
  const float housingWidth = m_variant == AwakeningVariant::Horizontal ? width() : diameter;
  const float x = (width() - housingWidth) * .5F;
  const float y = (height() - diameter) * .5F;
  m_housing->setPosition(x, y);
  m_housing->setFrameSize(housingWidth, diameter);
  m_input->setPosition(x, y);
  m_input->setFrameSize(housingWidth, diameter);
  const float glyphSize = m_dimensions.glyphSize * (diameter / m_dimensions.height);
  constexpr AwakeningDimensions defaults;
  // Give an overflowing glyph its own raster bounds, with the original margin for the halo.
  const float glyphFrame =
      glyphSize > diameter ? glyphSize * (defaults.height / defaults.glyphSize) : diameter;
  m_glyph->setFrameSize(glyphFrame, glyphFrame);
  m_glyph->setGlyphSize(glyphSize);
  applyProgress(m_progress);
  updateStyle();
}

void AwakeningToggle::updateStyle() {
  auto style = m_housing->style();
  style.fill = colorForRole(ColorRole::SurfaceContainerLow);
  const bool showFocus = focused()
      && !static_cast<const AwakeningInputArea*>(m_input)->pointerFocus
      && InputDispatcher::keyboardModality();
  style.border = showFocus ? resolveColorSpec(focusRingColorSpec())
      : hovered()          ? colorForRole(ColorRole::Hover)
                           : colorForRole(ColorRole::OutlineVariant);
  style.borderWidth = showFocus ? Style::focusRingWidth : Style::borderWidth;
  style.radius = m_housing->height() * .5F;
  m_housing->setStyle(style);
  m_glyph->setColors(
      colorForRole(ColorRole::Primary),
      style.fill,
      colorForRole(ColorRole::OutlineVariant)
  );
  setOpacity(enabled() ? 1.0F : .55F);
}

void AwakeningToggle::applyProgress(float progress) {
  m_progress = progress;
  const float growth = progress * progress * (3.0F - 2.0F * progress);
  const bool horizontal = m_variant == AwakeningVariant::Horizontal;
  const float diameter = m_housing->height();
  const float inset = (diameter - m_glyph->width()) * .5F;
  const float travel = m_housing->width() - diameter;
  const float offset = horizontal ? travel * (Style::rtl() ? 1.0F - growth : growth) : 0.0F;
  m_glyph->setPosition(m_housing->x() + inset + offset, m_housing->y() + inset);
  constexpr float dormantAngle = -11.0F * std::numbers::pi_v<float> / 180.0F;
  m_glyph->setRotation(horizontal ? 0.0F : dormantAngle * (1.0F - growth));
  m_glyph->setProgress(growth);
}

void AwakeningToggle::stopAnimation() {
  if (m_animation != 0) {
    animationManager()->cancel(m_animation);
    m_animation = 0;
  }
}

void AwakeningToggle::activate() {
  if (!enabled()) {
    return;
  }
  const bool next = !m_checked;
  setChecked(next);
  if (auto callback = m_onChange) {
    callback(next);
  }
}
