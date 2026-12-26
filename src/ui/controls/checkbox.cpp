#include "ui/controls/checkbox.h"

#include "core/input/key_modifiers.h"
#include "core/input/keybind_matcher.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "ui/controls/glyph.h"
#include "ui/controls/selection_style.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <xkbcommon/xkbcommon-keysyms.h>

Checkbox::Checkbox() {
  auto checkGlyph = std::make_unique<Glyph>();
  checkGlyph->setGlyph("check");
  m_box = static_cast<selection::Indicator*>(
      addChild(std::make_unique<selection::Indicator>(*checkGlyph))
  );
  m_checkGlyph = static_cast<Glyph*>(addChild(std::move(checkGlyph)));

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
    if (!key.pressed || key.repeat || key.preedit || !m_enabled) {
      return;
    }
    const std::uint32_t mods =
        key.modifiers & (KeyMod::Ctrl | KeyMod::Shift | KeyMod::Alt | KeyMod::Super);
    if (!KeybindMatcher::matches(KeybindAction::Validate, key.sym, key.modifiers)
        && (key.sym != XKB_KEY_space || mods != 0U)) {
      return;
    }
    const bool next = !m_checked;
    m_checked = next;
    applyState();
    if (m_onChange) {
      m_onChange(next);
    }
  });
  area->setOnClick([this](const InputArea::PointerData& /*data*/) {
    if (!m_enabled) {
      return;
    }
    const bool next = !m_checked;
    m_checked = next;
    applyState();
    if (m_onChange) {
      m_onChange(next);
    }
  });
  m_inputArea = static_cast<InputArea*>(addChild(std::move(area)));

  applyState();
}

void Checkbox::setChecked(bool checked) {
  if (m_checked == checked) {
    return;
  }
  m_checked = checked;
  applyState();
}

void Checkbox::setEnabled(bool enabled) {
  if (m_enabled == enabled) {
    return;
  }
  m_enabled = enabled;
  if (m_inputArea != nullptr) {
    m_inputArea->setEnabled(enabled);
  }
  applyState();
}

void Checkbox::setOnChange(std::function<void(bool)> callback) { m_onChange = std::move(callback); }

void Checkbox::setScale(float scale) {
  m_scale = std::max(0.1F, scale);
  applyState();
  markLayoutDirty();
}

void Checkbox::setCheckedColors(
    std::optional<ColorSpec> fill,
    std::optional<ColorSpec> border,
    std::optional<ColorSpec> glyph
) {
  m_checkedFill = fill;
  m_checkedBorder = border;
  m_checkedGlyph = glyph;
  applyState();
}

bool Checkbox::hovered() const noexcept { return m_inputArea != nullptr && m_inputArea->hovered(); }

bool Checkbox::pressed() const noexcept { return m_inputArea != nullptr && m_inputArea->pressed(); }

void Checkbox::doLayout(Renderer& renderer) {
  const float touchSize = Style::controlHeightSm * m_scale;
  setSize(touchSize, touchSize);
  m_box->layoutIndicator(m_scale, Style::scaledRadiusSm(m_scale));

  if (m_checkGlyph != nullptr) {
    m_checkGlyph->setGlyphSize((Style::fontSizeBody + Style::spaceXs * 0.5F) * m_scale);
    m_checkGlyph->measure(renderer);
    m_checkGlyph->setPosition(
        std::round((touchSize - m_checkGlyph->width()) * 0.5F),
        std::round((touchSize - m_checkGlyph->height()) * 0.5F)
    );
  }

  if (m_inputArea != nullptr) {
    m_inputArea->setPosition(0.0F, 0.0F);
    m_inputArea->setFrameSize(width(), height());
  }
}

void Checkbox::applyState() {
  if (m_box == nullptr || m_checkGlyph == nullptr) {
    return;
  }

  m_box->update(
      m_checked,
      hovered(),
      m_inputArea->focused() && InputDispatcher::keyboardModality(),
      m_enabled,
      m_checkedFill,
      m_checkedBorder
  );
  m_checkGlyph->setColor(m_checkedGlyph.value_or(colorSpecFromRole(ColorRole::Primary)));
  setOpacity(m_enabled ? 1.0F : 0.55F);
}
