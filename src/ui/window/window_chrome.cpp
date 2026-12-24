#include "ui/window/window_chrome.h"

#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/node.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_connection.h"
#include "xdg-shell-client-protocol.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <linux/input-event-codes.h>
#include <memory>
#include <utility>

namespace ui {

  namespace {
    struct WindowResizeHandle {
      std::uint32_t edge;
      std::uint32_t cursor;
    };

    constexpr std::array kWindowResizeHandles{
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_TOP,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_LEFT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_RIGHT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE,
        },
        WindowResizeHandle{
            XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT,
            WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE,
        },
    };

    constexpr auto kDoubleClickInterval = std::chrono::milliseconds(400);
    constexpr float kDoubleClickMaxDelta = 6.0F;

    struct DoubleClickState {
      std::chrono::steady_clock::time_point lastPress;
      float lastX = 0.0F;
      float lastY = 0.0F;
      bool hasPrevious = false;
    };
  } // namespace

  std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      std::function<ToplevelSurface*()> getSurface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick,
      std::uint32_t cursor
  ) {
    auto area = std::make_unique<InputArea>();
    area->setParticipatesInLayout(false);
    area->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
    area->setCursorShape(cursor);

    auto clickState = std::make_shared<DoubleClickState>();
    area->setOnPress([&dispatcher,
                      getSurface = std::move(getSurface),
                      &wayland,
                      onDoubleClick = std::move(onDoubleClick),
                      clickState](const InputArea::PointerData& event) {
      if (!event.pressed) {
        return;
      }
      if (onDoubleClick) {
        const auto now = std::chrono::steady_clock::now();
        const bool withinTime =
            clickState->hasPrevious && (now - clickState->lastPress) <= kDoubleClickInterval;
        const bool withinDistance =
            std::abs(event.sceneX - clickState->lastX) <= kDoubleClickMaxDelta
            && std::abs(event.sceneY - clickState->lastY) <= kDoubleClickMaxDelta;
        if (withinTime && withinDistance) {
          clickState->hasPrevious = false;
          dispatcher.cancelPointerCapture();
          onDoubleClick();
          return;
        }
        clickState->lastPress = now;
        clickState->lastX = event.sceneX;
        clickState->lastY = event.sceneY;
        clickState->hasPrevious = true;
      }
      ToplevelSurface* surface = getSurface ? getSurface() : nullptr;
      if (event.serial && surface != nullptr && wayland.seat()) {
        dispatcher.cancelPointerCapture();
        surface->beginMove(event.serial);
      }
    });
    return area;
  }

  std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      ToplevelSurface& surface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick,
      std::uint32_t cursor
  ) {
    return makeWindowMoveArea(
        dispatcher,
        [&surface] { return &surface; },
        wayland,
        std::move(onDoubleClick),
        cursor
    );
  }

  std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      const std::unique_ptr<ToplevelSurface>& surface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick,
      std::uint32_t cursor
  ) {
    return makeWindowMoveArea(
        dispatcher,
        [&surface] { return surface.get(); },
        wayland,
        std::move(onDoubleClick),
        cursor
    );
  }

  WindowResizeEdges addWindowResizeEdges(
      Node& root,
      InputDispatcher& dispatcher,
      const std::function<xdg_toplevel*()>& getToplevel,
      const WaylandConnection& wayland
  ) {
    WindowResizeEdges edges{};
    for (std::size_t i = 0; i < kWindowResizeHandles.size(); ++i) {
      const auto handle = kWindowResizeHandles[i];
      auto area = std::make_unique<InputArea>();
      area->setParticipatesInLayout(false);
      area->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
      area->setCursorShape(handle.cursor);
      area->setOnPress([&dispatcher, getToplevel, &wayland, edge = handle.edge](
                           const InputArea::PointerData& event
                       ) {
        xdg_toplevel* toplevel = getToplevel ? getToplevel() : nullptr;
        if (event.pressed && event.serial && toplevel != nullptr && wayland.seat()) {
          dispatcher.cancelPointerCapture();
          xdg_toplevel_resize(toplevel, wayland.seat(), event.serial, edge);
        }
      });
      edges[i] = static_cast<InputArea*>(root.addChild(std::move(area)));
    }
    return edges;
  }

  void layoutWindowResizeEdges(
      Renderer& renderer,
      const WindowResizeEdges& edges,
      float width,
      float height,
      float inset,
      float corner
  ) {
    const float spanW = std::max(0.0F, width - 2.0F * corner);
    const float spanH = std::max(0.0F, height - 2.0F * corner);
    const float rightEdge = std::max(0.0F, width - inset);
    const float bottomEdge = std::max(0.0F, height - inset);
    const float rightCorner = std::max(0.0F, width - corner);
    const float bottomCorner = std::max(0.0F, height - corner);

    const std::array<LayoutRect, 8> bounds{{
        {corner, 0.0F, spanW, inset},
        {corner, bottomEdge, spanW, inset},
        {0.0F, corner, inset, spanH},
        {rightEdge, corner, inset, spanH},
        {0.0F, 0.0F, corner, corner},
        {rightCorner, 0.0F, corner, corner},
        {0.0F, bottomCorner, corner, corner},
        {rightCorner, bottomCorner, corner, corner},
    }};
    for (std::size_t i = 0; i < edges.size(); ++i) {
      if (auto* area = edges[i]) {
        area->setPosition(bounds[i].x, bounds[i].y);
        area->setSize(bounds[i].width, bounds[i].height);
        area->layout(renderer);
      }
    }
  }

} // namespace ui
