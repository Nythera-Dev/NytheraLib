#include "ui/controls/segmented.h"

#include "render/core/render_styles.h"
#include "render/scene/input_area.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/roving_list_nav.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/style.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

Segmented::Segmented() {
  setDirection(FlexDirection::Horizontal);
  setAlign(FlexAlign::Stretch);
  setGap(0.0F);
  applyOuterStyle();

  auto area = std::make_unique<InputArea>();
  area->setFocusable(true);
  area->setHitTestVisible(false);
  m_focusArea = static_cast<InputArea*>(addChild(std::move(area)));
  m_focusArea->setParticipatesInLayout(false);
  m_focusArea->setZIndex(2);

  m_rovingNav.setOptions(
      RovingListNavController::Options{
          .axis = RovingListNavAxis::Horizontal,
          .mode = RovingListNavMode::FollowFocus,
          .scrollIntoView = {},
          .syncIndexFromSelection = [this] { return m_selected; },
      }
  );
  m_rovingNav.bindFocusArea(m_focusArea);
}

std::size_t Segmented::addOption(std::string_view label) {
  return addOption(label, std::string_view{});
}

Button* Segmented::segmentButton(std::size_t index) const noexcept {
  return index < m_buttons.size() ? m_buttons[index] : nullptr;
}

std::size_t Segmented::addOption(std::string_view label, std::string_view glyph) {
  const std::size_t index = m_buttons.size();
  if (index > 0) {
    auto sep = makeSegmentSeparator();
    m_separators.push_back(sep.get());
    addChild(std::move(sep));
  }
  auto btn = makeSegmentButton(label, glyph, index);
  Button* raw = btn.get();
  m_buttons.push_back(raw);
  m_optionEnabled.push_back(true);
  m_rovingNav.registerItem(raw, [this, index] { setSelectedIndex(index); });
  addChild(std::move(btn));
  refreshVariants();
  return index;
}

void Segmented::setSelectedIndex(std::size_t index) { setSelectedIndexInternal(index, true); }

void Segmented::setSelectedIndexSilently(std::size_t index) {
  setSelectedIndexInternal(index, false);
}

void Segmented::setSelectedIndexInternal(std::size_t index, bool notify) {
  if (index >= m_buttons.size() || index == m_selected) {
    return;
  }
  m_selected = index;
  markLayoutDirty();
  refreshVariants();
  m_rovingNav.notifyExternalSelectionChanged();
  if (notify && m_onChange) {
    m_onChange(index);
  }
}

void Segmented::setFontSize(float size) {
  m_fontSize = size;
  const float fs = effectiveFontSize();
  for (Button* btn : m_buttons) {
    if (btn != nullptr) {
      if (btn->label() != nullptr) {
        btn->setFontSize(fs);
      }
      if (btn->glyph() != nullptr) {
        btn->setGlyphSize(fs);
      }
    }
  }
}

void Segmented::setScale(float scale) {
  m_scale = std::max(0.1F, scale);
  applyOuterStyle();
  const float fs = effectiveFontSize();
  for (Button* btn : m_buttons) {
    if (btn != nullptr) {
      applyButtonMetrics(*btn);
      if (btn->label() != nullptr) {
        btn->setFontSize(fs);
      }
      if (btn->glyph() != nullptr) {
        btn->setGlyphSize(fs);
      }
    }
  }
  const float ruleW = std::max(1.0F, Style::borderWidth * m_scale);
  for (Separator* sep : m_separators) {
    if (sep != nullptr) {
      sep->setThickness(ruleW);
    }
  }
  refreshVariants();
  markLayoutDirty();
}

void Segmented::setCompact(bool compact) {
  if (m_compact == compact) {
    return;
  }
  m_compact = compact;
  for (Button* btn : m_buttons) {
    if (btn != nullptr) {
      applyButtonMetrics(*btn);
    }
  }
  markLayoutDirty();
}

void Segmented::setPadding(float padding) {
  m_outerPadding = padding;
  Flex::setPadding(padding);
}

void Segmented::setPadding(float vertical, float horizontal) {
  m_outerPadding = vertical;
  Flex::setPadding(vertical, horizontal);
}

void Segmented::setPadding(float top, float right, float bottom, float left) {
  m_outerPadding = top;
  Flex::setPadding(top, right, bottom, left);
}

void Segmented::setOptionEnabled(std::size_t index, bool enabled) {
  if (index >= m_buttons.size())
    return;
  m_optionEnabled[index] = enabled;
  m_buttons[index]->setEnabled(m_enabled && enabled);
}

void Segmented::setOptionTooltip(std::size_t index, std::string_view text) {
  if (index < m_buttons.size() && m_buttons[index] != nullptr) {
    m_buttons[index]->setTooltip(text);
  }
}

void Segmented::clearOptions() {
  for (Button* btn : m_buttons) {
    if (btn != nullptr) {
      (void)removeChild(btn);
    }
  }
  for (Separator* sep : m_separators) {
    if (sep != nullptr) {
      (void)removeChild(sep);
    }
  }
  m_buttons.clear();
  m_optionEnabled.clear();
  m_selectionAnimation = 0;
  m_separators.clear();
  m_rovingNav.clearItems();
  m_selected = 0;
  if (animationManager())
    animationManager()->cancelForOwner(this);
  m_pillTargetX = m_pillTargetWidth = -1.0F;
  if (m_selectionPill != nullptr)
    m_selectionPill->setFrameSize(0.0F, 0.0F);
  markLayoutDirty();
}

void Segmented::setOnChange(std::function<void(std::size_t)> callback) {
  m_onChange = std::move(callback);
}

void Segmented::setSurfaceOpacity(float opacity) {
  const float clamped = std::clamp(opacity, 0.0F, 1.0F);
  if (m_surfaceOpacity == clamped) {
    return;
  }
  m_surfaceOpacity = clamped;
  applyOuterStyle();
}

void Segmented::setSurfaceRole(ColorRole role) {
  if (m_surfaceRole == role) {
    return;
  }
  m_surfaceRole = role;
  applyOuterStyle();
}

void Segmented::setEnabled(bool enabled) {
  if (m_enabled == enabled) {
    return;
  }
  m_enabled = enabled;
  m_focusArea->setEnabled(enabled);
  for (std::size_t i = 0; i < m_buttons.size(); ++i)
    m_buttons[i]->setEnabled(enabled && m_optionEnabled[i]);
  setOpacity(enabled ? 1.0F : 0.55F);
}

std::unique_ptr<Separator> Segmented::makeSegmentSeparator() {
  auto sep = std::make_unique<Separator>();
  sep->setOrientation(SeparatorOrientation::VerticalRule);
  sep->setThickness(std::max(1.0F, Style::borderWidth * m_scale));
  sep->setColor(colorSpecFromRole(ColorRole::OutlineVariant));
  sep->setFlexGrow(0.0F);
  return sep;
}

std::unique_ptr<Button>
Segmented::makeSegmentButton(std::string_view label, std::string_view glyph, std::size_t index) {
  auto btn = std::make_unique<Button>();
  if (!glyph.empty()) {
    btn->setGlyph(glyph);
    btn->setGlyphSize(effectiveFontSize());
  }
  if (!label.empty()) {
    btn->setText(label);
    btn->setFontSize(effectiveFontSize());
  }
  applyButtonMetrics(*btn);
  btn->setOnClick([this, index] { setSelectedIndex(index); });
  btn->setTabStop(false);
  btn->setFlexGrow(m_equalSegmentWidths ? 1.0F : 0.0F);
  btn->setContentAlign(ButtonContentAlign::Center);
  btn->setEnabled(m_enabled);
  return btn;
}

void Segmented::applyButtonMetrics(Button& button) const {
  if (m_compact) {
    button.setMinHeight(Style::controlHeightSm * m_scale);
    button.setPadding(Style::spaceXs * m_scale, Style::spaceSm * m_scale);
    return;
  }

  button.setMinHeight(Style::controlHeight * m_scale);
  button.setPadding(Style::spaceXs * m_scale, Style::spaceMd * m_scale);
}

void Segmented::setEqualSegmentWidths(bool equalWidths) {
  if (m_equalSegmentWidths == equalWidths) {
    return;
  }
  m_equalSegmentWidths = equalWidths;
  for (Button* b : m_buttons) {
    if (b != nullptr) {
      b->setFlexGrow(m_equalSegmentWidths ? 1.0F : 0.0F);
    }
  }
  markLayoutDirty();
}

void Segmented::refreshVariants() {
  for (auto* sep : m_separators) {
    sep->setVisible(false);
    sep->setParticipatesInLayout(false);
  }
  const std::size_t n = m_buttons.size();
  const bool mirrored = mirrorInRtl() && Style::rtl();
  m_radiiMirrored = mirrored;
  const std::size_t leftmost = mirrored ? n - 1 : 0;
  const std::size_t rightmost = mirrored ? 0 : n - 1;
  const float r = Style::scaledRadiusMd(m_scale);
  for (std::size_t i = 0; i < n; ++i) {
    if (m_buttons[i] == nullptr) {
      continue;
    }
    m_buttons[i]->setVariant(ButtonVariant::Tab);
    m_buttons[i]->setSelected(i == m_selected);
    auto ink = i == m_selected ? ColorRole::OnPrimary : ColorRole::OnSurface;
    auto hoverInk = i == m_selected ? ColorRole::OnPrimary : ColorRole::Primary;
    const auto state = [](ColorSpec bg, ColorSpec label) {
      return Button::ButtonStateColors{.bg = bg, .border = clearColorSpec(), .label = label};
    };
    m_buttons[i]->setCustomPalette(
        Button::ButtonPalette{
            .borderWidth = 0.0F,
            .normal = state(clearColorSpec(), colorSpecFromRole(ink)),
            .hover = state(clearColorSpec(), colorSpecFromRole(hoverInk)),
            .pressed = state(clearColorSpec(), colorSpecFromRole(hoverInk)),
            .disabled =
                state(clearColorSpec(), colorSpecFromRole(ink, Style::disabledForegroundAlpha)),
            .selected = std::nullopt,
        }
    );
    Radii radii;
    if (n == 1) {
      radii = Radii{r, r, r, r};
    } else if (i == leftmost) {
      radii = Radii{r, 0.0F, 0.0F, r};
    } else if (i == rightmost) {
      radii = Radii{0.0F, r, r, 0.0F};
    } else {
      radii = Radii{0.0F};
    }
    m_buttons[i]->setRadii(radii);
  }
}

void Segmented::applyOuterStyle() {
  Flex::setPadding(m_outerPadding);
  setFill(colorSpecFromRole(m_surfaceRole, m_surfaceOpacity));
  clearBorder();
  setRadius(Style::controlHeight * m_scale);
  if (m_selectionPill == nullptr) {
    auto pill = std::make_unique<Box>();
    m_selectionPill = pill.get();
    m_selectionPill->setFill(colorSpecFromRole(ColorRole::Primary));
    m_selectionPill->setHitTestVisible(false);
    m_selectionPill->setParticipatesInLayout(false);
    addChild(std::move(pill));
    m_selectionPill->setZIndex(-1);
  }
}

void Segmented::setAnimationManager(AnimationManager* manager) {
  if (manager == animationManager())
    return;
  Flex::setAnimationManager(manager);
  m_selectionAnimation = 0;
  m_pillTargetWidth = -1;
  markLayoutDirty();
}

void Segmented::doLayout(Renderer& renderer) {
  if (m_radiiMirrored != (mirrorInRtl() && Style::rtl())) {
    refreshVariants();
  }
  Flex::doLayout(renderer);
  m_rovingNav.layoutOverlay(width(), height());
  if (m_selectionPill != nullptr
      && m_selected < m_buttons.size()
      && m_buttons[m_selected] != nullptr) {
    const float targetX = m_buttons[m_selected]->x();
    const float targetWidth = m_buttons[m_selected]->width();
    m_selectionPill->setRadius(height() * .5F);
    m_selectionPill->setFrameSize(m_selectionPill->width(), height());
    if (std::abs(targetX - m_pillTargetX) > .001F
        || std::abs(targetWidth - m_pillTargetWidth) > .001F) {
      const float fromX = m_selectionPill->x();
      const float fromWidth = m_selectionPill->width();
      const bool animate = animationManager() && m_pillTargetWidth > 0;
      m_pillTargetX = targetX;
      m_pillTargetWidth = targetWidth;
      auto move = [this, fromX, fromWidth, targetX, targetWidth](float t) {
        m_selectionPill->setPosition(std::lerp(fromX, targetX, t), 0);
        m_selectionPill->setFrameSize(std::lerp(fromWidth, targetWidth, t), height());
      };
      if (animate) {
        animationManager()->cancel(m_selectionAnimation);
        m_selectionAnimation =
            animationManager()->animate(0, 1, 180, Easing::EaseOutCubic, move, {}, this);
        markPaintDirty();
      } else
        move(1);
    }
  }
}

float Segmented::effectiveFontSize() const noexcept {
  return (m_fontSize > 0.0F ? m_fontSize : Style::fontSizeBody) * m_scale;
}
