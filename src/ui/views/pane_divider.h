#pragma once

#include "ui/palette.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

class Flex;
struct PointerEvent;

namespace ui {

  inline constexpr float kPaneDividerWidth = 4.0F;
  inline constexpr float kPaneDividerHitSlop = 2.0F;

  struct PaneDividerOptions {
    // False for leading panes (e.g. left sidebar: dragging right increases width).
    // True for trailing panes (e.g. right preview pane: dragging left increases width).
    bool trailing = false;
    float width = kPaneDividerWidth;
    float hitSlop = kPaneDividerHitSlop;
    ColorRole idleRole = ColorRole::OutlineVariant;
    ColorRole hoverRole = ColorRole::OutlineVariant;
    ColorRole dragRole = ColorRole::OnSurfaceVariant;
    float idleOpacity = 0.0F;
    float hoverOpacity = 0.72F;
    float dragOpacity = 0.55F;
    std::function<float(float proposedWidth)> clampWidth;
    std::function<void(float width)> onWidthChanged;
    std::function<void(float width)> onCommitWidth;
    std::function<void()> onCancelResize;
    std::function<void(std::uint32_t shape)> onSetCursor;
    std::function<void()> onCancelPointerCapture;
    std::function<void()> onPointerLeave;
    std::function<void()> onRequestLayout;
    std::function<void()> onRequestRedraw;
  };

  class PaneDivider {
  public:
    explicit PaneDivider(PaneDividerOptions options = {});

    [[nodiscard]] std::unique_ptr<Flex> buildNode();
    [[nodiscard]] Flex* node() const noexcept { return m_node; }
    void detachNode() noexcept {
      m_node = nullptr;
      m_line = nullptr;
      cancel();
    }

    void setVisible(bool visible);
    [[nodiscard]] bool visible() const noexcept;
    [[nodiscard]] bool hovered() const noexcept { return m_hovered; }
    [[nodiscard]] bool resizing() const noexcept { return m_drag.has_value(); }

    void cancel();
    bool handlePointer(const PointerEvent& event, float x, float y, float currentPaneWidth);

  private:
    struct DragState {
      float startX = 0.0F;
      float startWidth = 0.0F;
    };

    void updateVisual();
    [[nodiscard]] bool hitTest(float x, float y) const;

    PaneDividerOptions m_options;
    Flex* m_node = nullptr;
    Flex* m_line = nullptr;
    bool m_hovered = false;
    std::optional<DragState> m_drag;
  };

} // namespace ui
