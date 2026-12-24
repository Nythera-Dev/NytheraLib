#include "ui/window/detached_window_host.h"

#include "cursor-shape-v1-client-protocol.h"
#include "render/scene/input_area.h"
#include "ui/window/window_size.h"
#include "wayland/wayland_connection.h"
#include "xdg-shell-client-protocol.h"

#include <algorithm>
#include <linux/input-event-codes.h>

namespace ui {

  DetachedWindowHost::DetachedWindowHost(
      WaylandConnection& connection,
      RenderContext& renderContext,
      AnimationManager& animations
  )
      : ToplevelSurface(connection), m_connection(connection) {
    setRenderContext(&renderContext);
    setAnimationManager(&animations);
    setConfigureCallback([this](std::uint32_t, std::uint32_t) { requestLayout(); });
  }

  bool DetachedWindowHost::open(
      ToplevelSurface* parent,
      ToplevelSurfaceConfig config,
      std::uint32_t fallbackWidth,
      std::uint32_t fallbackHeight
  ) {
    const auto* output = parent ? m_connection.outputForSurface(parent->wlSurface()) : nullptr;
    const auto& outputs = m_connection.outputs();
    auto selected = std::ranges::find(outputs, output, &WaylandOutput::output);
    if (selected == outputs.end())
      selected = outputs.begin();
    const bool present = selected != outputs.end();
    const auto width = present && selected->logicalWidth > 0
        ? static_cast<std::uint32_t>(selected->logicalWidth)
        : fallbackWidth;
    const auto height = present && selected->logicalHeight > 0
        ? static_cast<std::uint32_t>(selected->logicalHeight)
        : fallbackHeight;
    const auto size = restoredWindowSize(
        config.width,
        config.height,
        config.minWidth,
        config.minHeight,
        width,
        height
    );
    config.width = size.first;
    config.height = size.second;
    config.minWidth = std::min(config.minWidth, config.width);
    config.minHeight = std::min(config.minHeight, config.height);
    config.parent = parent ? parent->xdgToplevel() : nullptr;
    if (!config.enableDecorationNegotiation) {
      config.enableDecorationNegotiation = true;
      config.decorationPreference = ToplevelDecorationPreference::ClientSide;
    }
    return initialize(present ? selected->output : nullptr, config);
  }

  DetachedWindowHost::ResizeEdges DetachedWindowHost::addResizeEdges(Node& root) {
    constexpr std::array sides{
        XDG_TOPLEVEL_RESIZE_EDGE_TOP,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM,
        XDG_TOPLEVEL_RESIZE_EDGE_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_RIGHT,
        XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT,
        XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT,
    };
    constexpr std::array cursors{
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NESW_RESIZE,
        WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NWSE_RESIZE,
    };
    ResizeEdges edges{};
    for (std::size_t i = 0; i < sides.size(); ++i) {
      auto area = std::make_unique<InputArea>();
      area->setParticipatesInLayout(false);
      area->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
      area->setCursorShape(cursors[i]);
      area->setOnPress([this, side = sides[i]](const InputArea::PointerData& data) {
        if (data.pressed && xdgToplevel() && m_connection.seat())
          xdg_toplevel_resize(xdgToplevel(), m_connection.seat(), data.serial, side);
      });
      edges[i] = static_cast<InputArea*>(root.addChild(std::move(area)));
    }
    return edges;
  }

  void DetachedWindowHost::layoutResizeEdges(
      const ResizeEdges& edges,
      float width,
      float height,
      float edge,
      float corner
  ) {
    const auto w = std::max(0.0F, width - 2 * corner);
    const auto h = std::max(0.0F, height - 2 * corner);
    const auto right = [&](float size) { return std::max(0.0F, width - size); };
    const auto bottom = [&](float size) { return std::max(0.0F, height - size); };
    const std::array<LayoutRect, 8> bounds{{
        {corner, 0, w, edge},
        {corner, bottom(edge), w, edge},
        {0, corner, edge, h},
        {right(edge), corner, edge, h},
        {0, 0, corner, corner},
        {right(corner), 0, corner, corner},
        {0, bottom(corner), corner, corner},
        {right(corner), bottom(corner), corner, corner},
    }};
    for (std::size_t i = 0; i < bounds.size(); ++i) {
      if (auto* area = edges[i]) {
        area->setPosition(bounds[i].x, bounds[i].y);
        area->setFrameSize(bounds[i].width, bounds[i].height);
      }
    }
  }

} // namespace ui
