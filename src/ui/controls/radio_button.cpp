#include "ui/controls/radio_button.h"

#include "core/input/key_modifiers.h"
#include "core/input/keybind_matcher.h"
#include "render/animation/animation_manager.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "ui/controls/box.h"
#include "ui/controls/selection_style.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <memory>
#include <xkbcommon/xkbcommon-keysyms.h>

RadioButton::RadioButton() {
  auto inner = std::make_unique<Box>();
  m_outer =
      static_cast<selection::Indicator*>(addChild(std::make_unique<selection::Indicator>(*inner)));
  m_inner = static_cast<Box*>(addChild(std::move(inner)));

  auto area = std::make_unique<InputArea>();
  area->setFocusable(true);
  area->setTabStop(true);
  area->setOnEnter([this](const InputArea::PointerData& /*data*/) { applyState(); });
  area->setOnLeave([this] { applyState(); });
  area->setOnPress([this](const InputArea::PointerData& /*data*/) { applyState(); });
  area->setOnFocusGain([this] { applyState(); });
  area->setOnFocusLoss([this] { applyState(); });
  area->setOnKeyboardModalityChange([this] { applyState(); });
  area->setOnKeyDown([this](const InputArea::KeyData& key) {
    if (!key.pressed
        || key.repeat
        || key.preedit
        || !m_enabled
        || (!KeybindMatcher::matches(KeybindAction::Validate, key.sym, key.modifiers)
            && (key.sym != XKB_KEY_space
                || (key.modifiers & (KeyMod::Ctrl | KeyMod::Shift | KeyMod::Alt | KeyMod::Super))
                    != 0))) {
      return;
    }
    if (!m_checked) {
      setChecked(true);
      if (m_onChange) {
        m_onChange(true);
      }
    }
  });
  area->setOnClick([this](const InputArea::PointerData& /*data*/) {
    if (!m_enabled) {
      return;
    }
    if (!m_checked) {
      setChecked(true);
      if (m_onChange) {
        m_onChange(true);
      }
    }
  });
  m_inputArea = static_cast<InputArea*>(addChild(std::move(area)));

  applyState();
}

void RadioButton::setChecked(bool checked) {
  if (m_checked == checked) {
    return;
  }
  m_checked = checked;
  applyState();
}

void RadioButton::setEnabled(bool enabled) {
  if (m_enabled == enabled) {
    return;
  }
  m_enabled = enabled;
  if (m_inputArea != nullptr) {
    m_inputArea->setEnabled(enabled);
  }
  applyState();
}

void RadioButton::setOnChange(std::function<void(bool)> callback) {
  m_onChange = std::move(callback);
}

void RadioButton::setScale(float scale) {
  m_scale = std::max(0.1F, scale);
  applyState();
  markLayoutDirty();
}

bool RadioButton::hovered() const noexcept {
  return m_inputArea != nullptr && m_inputArea->hovered();
}

bool RadioButton::pressed() const noexcept {
  return m_inputArea != nullptr && m_inputArea->pressed();
}

void RadioButton::doLayout(Renderer& /*renderer*/) {
  const float touchSize = Style::controlHeightSm * m_scale;
  const float innerSize = 15.0F * m_scale;
  const float inset = (touchSize - innerSize) * .5F;
  setSize(touchSize, touchSize);
  m_outer->layoutIndicator(m_scale, 11.0F * m_scale);
  m_inner->setPosition(inset, inset);
  m_inner->setFrameSize(innerSize, innerSize);
  m_inner->setRadius(innerSize * .5F);

  if (m_inputArea != nullptr) {
    m_inputArea->setPosition(0.0F, 0.0F);
    m_inputArea->setFrameSize(width(), height());
  }
}

void RadioButton::applyState() {
  if (m_outer == nullptr || m_inner == nullptr) {
    return;
  }

  m_outer->update(
      m_checked,
      hovered(),
      m_inputArea->focused() && InputDispatcher::keyboardModality(),
      m_enabled
  );
  constexpr float kRadioInnerBorderAlpha = 0.42F;
  m_inner->setFill(colorSpecFromRole(ColorRole::SurfaceContainerHigh));
  m_inner->setBorder(
      colorSpecFromRole(ColorRole::Primary, kRadioInnerBorderAlpha),
      Style::borderWidth * m_scale
  );
  setOpacity(m_enabled ? 1.0F : 0.55F);
}
