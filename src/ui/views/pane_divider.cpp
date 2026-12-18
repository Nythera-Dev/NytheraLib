#include "ui/views/pane_divider.h"

#include "cursor-shape-v1-client-protocol.h"
#include "render/scene/node.h"
#include "ui/controls/flex.h"
#include "wayland/wayland_seat.h"

#include <cmath>
#include <linux/input-event-codes.h>

namespace ui {

  PaneDivider::PaneDivider(PaneDividerOptions options) : m_options(std::move(options)) {}

  std::unique_ptr<Flex> PaneDivider::buildNode() {
    auto divider = std::make_unique<Flex>();
    divider->setDirection(FlexDirection::Horizontal);
    divider->setAlign(FlexAlign::Stretch);
    divider->setJustify(FlexJustify::Center);
    divider->setMinWidth(m_options.width);
    divider->setMaxWidth(m_options.width);
    divider->setFillHeight(true);

    auto line = std::make_unique<Flex>();
    line->setMinWidth(1.0F);
    line->setMaxWidth(1.0F);
    line->setFillHeight(true);
    m_line = static_cast<Flex*>(divider->addChild(std::move(line)));
    m_node = divider.get();
    updateVisual();
    return divider;
  }

  void PaneDivider::setVisible(bool visible) {
    if (!m_node) {
      return;
    }
    m_node->setVisible(visible);
    m_node->setParticipatesInLayout(visible);
    if (!visible) {
      cancel();
    }
  }

  bool PaneDivider::visible() const noexcept { return m_node != nullptr && m_node->visible(); }

  void PaneDivider::cancel() {
    const bool wasActive = m_hovered || m_drag.has_value();
    m_hovered = false;
    m_drag.reset();
    if (wasActive) {
      updateVisual();
      if (m_options.onCancelResize) {
        m_options.onCancelResize();
      }
      if (m_options.onRequestRedraw) {
        m_options.onRequestRedraw();
      }
    }
  }

  void PaneDivider::updateVisual() {
    if (!m_node || !m_line) {
      return;
    }
    if (m_drag.has_value()) {
      m_line->setMinWidth(2.0F);
      m_line->setMaxWidth(2.0F);
      m_line->setFill(colorSpecFromRole(m_options.dragRole, m_options.dragOpacity));
    } else if (m_hovered) {
      m_line->setMinWidth(2.0F);
      m_line->setMaxWidth(2.0F);
      m_line->setFill(colorSpecFromRole(m_options.hoverRole, m_options.hoverOpacity));
    } else if (m_options.idleOpacity > 0.0F) {
      m_line->setMinWidth(1.0F);
      m_line->setMaxWidth(1.0F);
      m_line->setFill(colorSpecFromRole(m_options.idleRole, m_options.idleOpacity));
    } else {
      m_line->setMinWidth(1.0F);
      m_line->setMaxWidth(1.0F);
      m_line->setFill(clearColorSpec());
    }
  }

  bool PaneDivider::hitTest(float x, float y) const {
    if (!m_node || !m_node->visible()) {
      return false;
    }
    float dx = 0.0F;
    float dy = 0.0F;
    Node::absolutePosition(m_node, dx, dy);
    return x >= dx - m_options.hitSlop
        && x < dx + m_node->width() + m_options.hitSlop
        && y >= dy
        && y < dy + m_node->height();
  }

  bool PaneDivider::handlePointer(
      const PointerEvent& event,
      float x,
      float y,
      float currentPaneWidth
  ) {
    if (!m_node || !m_node->visible()) {
      return false;
    }

    if (m_drag.has_value()) {
      if (event.type == PointerEvent::Type::Leave) {
        cancel();
        return true;
      }
      if (m_options.onSetCursor) {
        m_options.onSetCursor(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE);
      }
      if (event.type == PointerEvent::Type::Motion) {
        const float delta = m_options.trailing ? (m_drag->startX - x) : (x - m_drag->startX);
        float nextWidth = m_drag->startWidth + delta;
        if (m_options.clampWidth) {
          nextWidth = m_options.clampWidth(nextWidth);
        }
        if (std::abs(nextWidth - currentPaneWidth) >= 0.5F && m_options.onWidthChanged) {
          m_options.onWidthChanged(nextWidth);
        }
        if (m_options.onRequestLayout) {
          m_options.onRequestLayout();
        }
        return true;
      }
      if (event.type == PointerEvent::Type::Button
          && event.button == BTN_LEFT
          && !event.pressed) {
        const float delta = m_options.trailing ? (m_drag->startX - x) : (x - m_drag->startX);
        float finalWidth = m_drag->startWidth + delta;
        if (m_options.clampWidth) {
          finalWidth = m_options.clampWidth(finalWidth);
        }
        m_drag.reset();
        m_hovered = hitTest(x, y);
        updateVisual();
        if (m_options.onCancelPointerCapture) {
          m_options.onCancelPointerCapture();
        }
        if (m_options.onCommitWidth) {
          m_options.onCommitWidth(finalWidth);
        }
        if (m_options.onRequestRedraw) {
          m_options.onRequestRedraw();
        }
        return true;
      }
      return true;
    }

    const bool over = event.type != PointerEvent::Type::Leave && hitTest(x, y);
    if (over != m_hovered) {
      m_hovered = over;
      updateVisual();
      if (m_options.onRequestRedraw) {
        m_options.onRequestRedraw();
      }
    }
    if (!over) {
      return false;
    }

    if (event.type == PointerEvent::Type::Button && event.button == BTN_LEFT && event.pressed) {
      if (m_options.onCancelPointerCapture) {
        m_options.onCancelPointerCapture();
      }
      if (m_options.onPointerLeave) {
        m_options.onPointerLeave();
      }
      m_drag = DragState{.startX = x, .startWidth = currentPaneWidth};
      updateVisual();
      if (m_options.onSetCursor) {
        m_options.onSetCursor(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE);
      }
      if (m_options.onRequestRedraw) {
        m_options.onRequestRedraw();
      }
      return true;
    }

    if (event.type == PointerEvent::Type::Motion || event.type == PointerEvent::Type::Enter) {
      if (m_options.onPointerLeave) {
        m_options.onPointerLeave();
      }
      if (m_options.onSetCursor) {
        m_options.onSetCursor(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE);
      }
      return true;
    }

    return false;
  }

} // namespace ui
