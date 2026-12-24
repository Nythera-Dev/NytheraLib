#pragma once

#include "ui/controls/flex.h"
#include "ui/window/window_decorations.h"

#include <functional>

class Button;
class InputArea;
class InputDispatcher;
class ToplevelSurface;
class WaylandConnection;

namespace ui {

  // Slim 26px client-side decoration strip matching Nythera Files' window chrome:
  // drag-to-move (with optional double-click maximise/restore) + Minimise / Maximise-Restore /
  // Close.
  class WindowDecorationStrip final : public Flex {
  public:
    struct Callbacks {
      std::function<void()> onMinimize;
      std::function<void()> onToggleMaximize;
      std::function<void()> onClose;
    };

    // Full constructor wiring a live Wayland drag/double-click move area.
    WindowDecorationStrip(
        InputDispatcher& dispatcher,
        std::function<ToplevelSurface*()> getSurface,
        const WaylandConnection& wayland,
        Callbacks callbacks
    );

    // Lightweight constructor for unit tests / non-Wayland layout checks.
    explicit WindowDecorationStrip(Callbacks callbacks = {});

    void sync(
        WindowDecorationsMode mode,
        DesktopDecorationPolicy policy,
        ToplevelSurface* surface,
        bool sendPreference
    );

    void setMaximizedState(bool maximized);

    [[nodiscard]] Button* minimizeButton() const noexcept { return m_minimizeButton; }
    [[nodiscard]] Button* maximizeButton() const noexcept { return m_maximizeButton; }
    [[nodiscard]] Button* closeButton() const noexcept { return m_closeButton; }
    [[nodiscard]] InputArea* moveArea() const noexcept { return m_moveArea; }

  protected:
    void doArrange(Renderer& renderer, const LayoutRect& rect) override;

  private:
    void initControls(Callbacks callbacks);

    InputArea* m_moveArea = nullptr;
    Button* m_minimizeButton = nullptr;
    Button* m_maximizeButton = nullptr;
    Button* m_closeButton = nullptr;
  };

} // namespace ui
