#pragma once

#include "render/animation/animation_manager.h"
#include "ui/controls/box.h"

namespace selection {
  // Shared housing for the two discrete indicators. The hit target stays on the owner.
  class Indicator final : public Box {
  public:
    explicit Indicator(Node& mark) : m_mark(mark) {
      auto glow = std::make_unique<Box>();
      m_glow = glow.get();
      glow->setZIndex(-1);
      glow->setHitTestVisible(false);
      addChild(std::move(glow));
      m_palette = paletteChanged().connect([this] { paint(); });
    }

    void layoutIndicator(float scale, float radius) {
      m_scale = scale;
      const float size = 22.0F * scale;
      const float inset = (Style::controlHeightSm * scale - size) * .5F;
      setPosition(inset, inset);
      setFrameSize(size, size);
      setRadius(radius);
      m_glow->setFrameSize(size, size);
      m_glow->setRadius(radius);
      paint();
    }

    void update(
        bool checked,
        bool hover,
        bool focus,
        bool enabled,
        std::optional<ColorSpec> fill = {},
        std::optional<ColorSpec> border = {}
    ) {
      m_hover = hover;
      m_focus = focus;
      m_enabled = enabled;
      m_fillOverride = fill;
      m_borderOverride = border;
      const float target = checked ? 1.0F : 0.0F;
      if (m_target != target) {
        m_target = target;
        if (auto* manager = animationManager()) {
          manager->cancel(m_animation);
          m_animation = manager->animate(
              m_progress,
              target,
              Style::animFast,
              Easing::EaseOutCubic,
              [this](float value) {
                m_progress = value;
                paint();
              },
              {},
              this
          );
          markPaintDirty();
        } else {
          m_progress = target;
        }
      }
      paint();
    }

    void setAnimationManager(AnimationManager* manager) override {
      if (animationManager() == manager)
        return;
      m_animation = 0;
      m_progress = m_target;
      Box::setAnimationManager(manager);
      paint();
    }

  private:
    void paint() {
      const auto accent = colorForRole(ColorRole::Primary);
      const auto surface = colorForRole(ColorRole::SurfaceContainerLow);
      const auto neutral = colorForRole(
          m_hover && m_enabled ? ColorRole::OnSurfaceVariant : ColorRole::OutlineVariant
      );
      const auto fill =
          m_fillOverride ? resolveColorSpec(*m_fillOverride) : lerpColor(surface, accent, .08F);
      const auto rim = m_borderOverride ? resolveColorSpec(*m_borderOverride) : accent;
      setFill(lerpColor(surface, fill, m_progress));
      setBorder(
          m_focus && m_enabled ? resolveColorSpec(focusRingColorSpec())
                               : lerpColor(neutral, rim, m_progress),
          Style::borderWidth * m_scale
      );
      auto glow = m_glow->style();
      glow.outerShadow = true;
      glow.softness = 5.0F * m_scale;
      glow.fill = accent;
      glow.fill.a *= m_enabled ? .38F * m_progress : 0.0F;
      m_glow->setStyle(glow);
      m_glow->setVisible(glow.fill.a > 0);
      m_mark.setOpacity(m_progress);
      m_mark.setVisible(m_progress > 0);
    }
    Node& m_mark;
    Box* m_glow = nullptr;
    Signal<>::ScopedConnection m_palette;
    std::optional<ColorSpec> m_fillOverride, m_borderOverride;
    float m_progress = 0, m_target = 0, m_scale = 1;
    bool m_hover = false, m_focus = false, m_enabled = true;
    AnimationManager::Id m_animation = 0;
  };
} // namespace selection
