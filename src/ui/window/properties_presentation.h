#pragma once

#include "render/animation/animation_manager.h"
#include "ui/controls/box.h"
#include "ui/settings_layout.h"

#include <cmath>

namespace ui {
  inline void applyPropertiesWindowSurface(Flex& root, PanelTransparencyMode transparency) {
    applyDetachedWindowSurface(root, transparency);
  }

  // Multi-page Properties surfaces share the Files slide, fade and tab underline.
  // The consumer owns page content, scroll restoration and removal of the outgoing page.
  struct PropertiesPageTransition {
    static constexpr float durationMs = 200.0F;
    static constexpr auto easing = Easing::EaseOutCubic;

    static void position(
        Node& incoming,
        Node* outgoing,
        Box& underline,
        float direction,
        float progress,
        float fromX,
        float fromWidth,
        float targetX,
        float targetWidth,
        float underlineBottom
    ) {
      constexpr float travel = 24.0F;
      constexpr float thickness = 2.0F;
      underline.setPosition(std::lerp(fromX, targetX, progress), underlineBottom - thickness);
      underline.setFrameSize(std::lerp(fromWidth, targetWidth, progress), thickness);
      if (outgoing) {
        outgoing->setPosition(-direction * travel * progress, 0);
        outgoing->setOpacity(1 - progress);
      }
      incoming.setPosition(direction * travel * (1 - progress), 0);
      incoming.setOpacity(progress);
    }
  };
} // namespace ui
