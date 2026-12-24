#include "ui/window/window_decoration_strip.h"

#include "render/scene/input_area.h"
#include "ui/controls/button.h"
#include "ui/style.h"
#include "ui/window/window_chrome.h"
#include "wayland/toplevel_surface.h"

#include <memory>
#include <utility>

namespace ui {

  namespace {
    std::unique_ptr<Button> makeWindowControlButton(
        std::string_view glyph,
        std::string_view tooltip,
        std::function<void()> action,
        Button** out
    ) {
      auto button = std::make_unique<Button>();
      button->setGlyph(glyph);
      button->setGlyphSize(14.0F);
      button->setVariant(ButtonVariant::Ghost);
      button->useForegroundHover();
      button->setControlHeight(24.0F);
      button->setMinWidth(24.0F);
      button->setMaxWidth(24.0F);
      button->setPadding(2.0F);
      button->setRadius(Style::scaledRadiusSm(1.0F));
      button->setFocusHighlightEnabled(false);
      button->setTooltip(tooltip);
      button->setOnClick(std::move(action));
      if (out != nullptr) {
        *out = button.get();
      }
      return button;
    }
  } // namespace

  WindowDecorationStrip::WindowDecorationStrip(
      InputDispatcher& dispatcher,
      std::function<ToplevelSurface*()> getSurface,
      const WaylandConnection& wayland,
      Callbacks callbacks
  ) {
    setAlign(FlexAlign::Center);
    setGap(2.0F);
    setMinHeight(26.0F);
    setPadding(0.0F, 2.0F);

    auto moveArea =
        makeWindowMoveArea(dispatcher, std::move(getSurface), wayland, callbacks.onToggleMaximize);
    m_moveArea = static_cast<InputArea*>(addChild(std::move(moveArea)));
    initControls(std::move(callbacks));
  }

  WindowDecorationStrip::WindowDecorationStrip(Callbacks callbacks) {
    setAlign(FlexAlign::Center);
    setGap(2.0F);
    setMinHeight(26.0F);
    setPadding(0.0F, 2.0F);
    initControls(std::move(callbacks));
  }

  void WindowDecorationStrip::initControls(Callbacks callbacks) {
    auto spacer = std::make_unique<Flex>();
    spacer->setFlexGrow(1.0F);
    spacer->setHitTestVisible(false);
    addChild(std::move(spacer));

    addChild(makeWindowControlButton(
        "minus",
        "Minimise",
        std::move(callbacks.onMinimize),
        &m_minimizeButton
    ));
    addChild(makeWindowControlButton(
        "square",
        "Maximise",
        std::move(callbacks.onToggleMaximize),
        &m_maximizeButton
    ));
    addChild(makeWindowControlButton("x", "Close", std::move(callbacks.onClose), &m_closeButton));
  }

  void WindowDecorationStrip::sync(
      WindowDecorationsMode mode,
      DesktopDecorationPolicy policy,
      ToplevelSurface* surface,
      bool sendPreference
  ) {
    const auto negotiatedMode =
        surface ? surface->decorationMode() : ToplevelDecorationMode::Unknown;
    const auto resolved = resolveWindowDecorations(mode, policy, negotiatedMode);
    if (sendPreference && surface != nullptr) {
      surface->setDecorationPreference(resolved.requestedPreference);
    }

    const bool showStrip = resolved.showClientDecorationStrip;
    const bool changedLayout = visible() != showStrip;
    setVisible(showStrip);
    setParticipatesInLayout(showStrip);
    setMaximizedState(surface != nullptr && surface->isMaximized());

    if (surface != nullptr && (changedLayout || sendPreference)) {
      surface->requestLayout();
    }
  }

  void WindowDecorationStrip::setMaximizedState(bool maximized) {
    if (m_maximizeButton != nullptr) {
      m_maximizeButton->setGlyph(maximized ? "copy" : "square");
      m_maximizeButton->setTooltip(maximized ? "Restore" : "Maximise");
    }
  }

  void WindowDecorationStrip::doArrange(Renderer& renderer, const LayoutRect& rect) {
    Flex::doArrange(renderer, rect);
    if (m_moveArea != nullptr) {
      m_moveArea->setPosition(0.0F, 0.0F);
      m_moveArea->setSize(rect.width, rect.height);
      m_moveArea->layout(renderer);
    }
  }

} // namespace ui
