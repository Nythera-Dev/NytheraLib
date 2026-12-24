#pragma once

#include "render/animation/animation_manager.h"
#include "render/render_context.h"
#include "wayland/toplevel_surface.h"

#include <array>

class InputArea;

namespace ui {

  // Shared plumbing for detached scene-backed toplevels. Consumers own their scene,
  // input dispatch, close policy and persistent state.
  class DetachedWindowHost : public ToplevelSurface {
  public:
    DetachedWindowHost(
        WaylandConnection& connection,
        RenderContext& renderContext,
        AnimationManager& animations
    );

    // Bind a parent, choose its current output, and fit the initial logical size.
    bool open(
        ToplevelSurface* parent,
        ToplevelSurfaceConfig config,
        std::uint32_t fallbackWidth,
        std::uint32_t fallbackHeight
    );

    using ResizeEdges = std::array<InputArea*, 8>;
    [[nodiscard]] ResizeEdges addResizeEdges(Node& root);
    void keepOpen() { setRunning(true); }
    static void layoutResizeEdges(
        const ResizeEdges& edges,
        float width,
        float height,
        float edge = 5,
        float corner = 10
    );

  private:
    WaylandConnection& m_connection;
  };

} // namespace ui
