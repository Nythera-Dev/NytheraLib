#include "ui/controls/standard_toggle.h"

#include "core/input/key_symbols.h"
#include "core/input/keybind_matcher.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/standard_toggle_visual.h"
#include "ui/controls/label.h"
#include "ui/style.h"

#include <cmath>
#include <memory>
#include <utility>

namespace {
  // CSS cubic-bezier(.4, 0, .2, 1): solve x for the curve parameter, then evaluate y.
  float toggleEase(float time) {
    float low = 0.0F;
    float high = 1.0F;
    for (int i = 0; i < 16; ++i) {
      const float t = (low + high) * .5F;
      const float rest = 1.0F - t;
      const float x = 1.2F * rest * rest * t + .6F * rest * t * t + t * t * t;
      if (x < time) {
        low = t;
      } else {
        high = t;
      }
    }
    const float t = (low + high) * .5F;
    return time >= 1.0F ? 1.0F : t * t * (3.0F - 2.0F * t);
  }
} // namespace

StandardToggle::StandardToggle(StandardToggleVariant variant, StandardToggleSize size)
    : m_variant(variant) {
  const bool horizontal = variant == StandardToggleVariant::Horizontal;
  const bool compact = size == StandardToggleSize::Compact;
  const LayoutSize visualSize = horizontal ? (compact ? LayoutSize{40, 22} : LayoutSize{66, 34})
                                           : (compact ? LayoutSize{24, 24} : LayoutSize{36, 36});

  setAlign(FlexAlign::Center);
  setGap(Style::spaceSm);
  auto label = std::make_unique<Label>();
  label->setFontSize(compact ? Style::fontSizeCaption : Style::fontSizeBody);
  label->setVisible(false);
  label->setParticipatesInLayout(false);
  m_label = label.get();
  addChild(std::move(label));

  auto visual = std::make_unique<StandardToggleVisual>(horizontal, visualSize);
  m_visual = visual.get();
  addChild(std::move(visual));

  auto input = std::make_unique<InputArea>();
  input->setParticipatesInLayout(false);
  input->setZIndex(1);
  input->setFocusable(true);
  input->setTabStop(true);
  input->setRetainsFocusOnPointerRelease(true);
  input->setOnFocusGain([this] {
    m_pointerFocus = !InputDispatcher::keyboardModality();
    updateStyle();
  });
  input->setOnFocusLoss([this] { updateStyle(); });
  input->setOnKeyboardModalityChange([this] {
    m_pointerFocus = !InputDispatcher::keyboardModality();
    updateStyle();
  });
  input->setOnPress([this](const InputArea::PointerData& pointer) {
    if (pointer.pressed) {
      m_pointerFocus = true;
      updateStyle();
    }
  });
  input->setOnEnter([this](const auto&) { updateStyle(); });
  input->setOnLeave([this] { updateStyle(); });
  input->setOnClick([this](const auto&) { activate(); });
  input->setOnKeyDown([this](const InputArea::KeyData& key) {
    if (key.pressed
        && !key.repeat
        && !key.preedit
        && ((key.modifiers == 0 && KeySymbol::isEnterOrSpace(key.sym))
            || KeybindMatcher::matches(KeybindAction::Validate, key.sym, key.modifiers))) {
      m_pointerFocus = false;
      updateStyle();
      activate();
    }
  });
  m_input = input.get();
  addChild(std::move(input));

  updateStyle();
  m_paletteConnection = paletteChanged().connect([this] { m_visual->refreshPalette(); });
}

void StandardToggle::setLabel(std::string_view text) {
  m_label->setText(text);
  m_label->setVisible(!text.empty());
  m_label->setParticipatesInLayout(!text.empty());
}

void StandardToggle::setChecked(bool checked) {
  if (m_checked == checked) {
    return;
  }
  m_checked = checked;
  stopAnimation();

  const float target = checked ? 1.0F : 0.0F;
  if (auto* manager = animationManager()) {
    const float start = m_progress;
    m_animation = manager->animate(
        0.0F,
        1.0F,
        350.0F * std::abs(target - start),
        Easing::Linear,
        [this, start, target](float time) {
          m_progress = std::lerp(start, target, toggleEase(time));
          updateStyle();
        },
        {},
        this
    );
    markPaintDirty();
  } else {
    setCheckedImmediate(checked);
  }
}

void StandardToggle::setCheckedImmediate(bool checked) {
  stopAnimation();
  m_checked = checked;
  m_progress = checked ? 1.0F : 0.0F;
  updateStyle();
}

void StandardToggle::setEnabled(bool enabled) {
  m_input->setEnabled(enabled);
  setOpacity(enabled ? 1.0F : .55F);
  updateStyle();
}

void StandardToggle::setOnChange(std::function<void(bool)> callback) {
  m_onChange = std::move(callback);
}

void StandardToggle::setTabFocusKey(std::string key) { m_input->setTabFocusKey(std::move(key)); }

void StandardToggle::setTooltip(std::string text) { m_input->setTooltip(std::move(text)); }

void StandardToggle::setRetainsFocusOnPointerRelease(bool retain) {
  m_input->setRetainsFocusOnPointerRelease(retain);
}

void StandardToggle::setAnimationManager(AnimationManager* manager) {
  if (manager != animationManager()) {
    setCheckedImmediate(m_checked);
    Flex::setAnimationManager(manager);
  }
}

void StandardToggle::doLayout(Renderer& renderer) {
  Flex::doLayout(renderer);
  m_input->setFrameSize(width(), height());
}

void StandardToggle::doArrange(Renderer& renderer, const LayoutRect& rect) {
  arrangeByLayout(renderer, rect);
}

void StandardToggle::updateStyle() {
  m_visual->setAppearance(
      m_progress,
      m_input->enabled()
          && m_input->focused()
          && !m_pointerFocus
          && InputDispatcher::keyboardModality()
  );
  m_label->setColor(
      colorSpecFromRole(m_input->hovered() ? ColorRole::OnSurface : ColorRole::OnSurfaceVariant)
  );
}

void StandardToggle::stopAnimation() {
  if (m_animation != 0) {
    animationManager()->cancel(m_animation);
    m_animation = 0;
  }
}

void StandardToggle::activate() {
  if (!m_input->enabled()) {
    return;
  }
  const bool next = !m_checked;
  setChecked(next);
  if (auto callback = m_onChange) {
    callback(next);
  }
}
