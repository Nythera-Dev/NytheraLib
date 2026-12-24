#pragma once

#include "cursor-shape-v1-client-protocol.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>

class InputArea;
class InputDispatcher;
class Node;
class Renderer;
class ToplevelSurface;
class WaylandConnection;
struct xdg_toplevel;

namespace ui {

  using WindowResizeEdges = std::array<InputArea*, 8>;

  // Creates a non-layout left-button drag handle that starts an interactive xdg_toplevel move.
  // When `onDoubleClick` is provided, two left presses within 400 ms and 6 px invoke
  // `onDoubleClick` (e.g. to toggle maximise/restore) instead of starting a move.
  [[nodiscard]] std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      std::function<ToplevelSurface*()> getSurface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick = {},
      std::uint32_t cursor = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB
  );

  [[nodiscard]] std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      ToplevelSurface& surface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick = {},
      std::uint32_t cursor = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB
  );

  [[nodiscard]] std::unique_ptr<InputArea> makeWindowMoveArea(
      InputDispatcher& dispatcher,
      const std::unique_ptr<ToplevelSurface>& surface,
      const WaylandConnection& wayland,
      std::function<void()> onDoubleClick = {},
      std::uint32_t cursor = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_GRAB
  );

  // Installs 8 non-layout resize edge/corner InputAreas onto `root`.
  [[nodiscard]] WindowResizeEdges addWindowResizeEdges(
      Node& root,
      InputDispatcher& dispatcher,
      const std::function<xdg_toplevel*()>& getToplevel,
      const WaylandConnection& wayland
  );

  // Lays out the 8 resize edges around a window of size `(width, height)`.
  void layoutWindowResizeEdges(
      Renderer& renderer,
      const WindowResizeEdges& edges,
      float width,
      float height,
      float inset = 6.0F,
      float corner = 8.0F
  );

} // namespace ui
