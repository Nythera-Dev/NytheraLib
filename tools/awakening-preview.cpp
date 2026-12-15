#include "core/input/key_symbols.h"
#include "render/animation/animation_manager.h"
#include "render/gl_shared_context.h"
#include "render/render_context.h"
#include "render/scene/input_dispatcher.h"
#include "ui/controls/awakening_toggle.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/palette.h"
#include "wayland/toplevel_surface.h"
#include "wayland/wayland_connection.h"

#include <array>
#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <print>
#include <string_view>
#include <utility>

namespace {

  std::unique_ptr<Flex> column(float gap) {
    auto layout = std::make_unique<Flex>();
    layout->setDirection(FlexDirection::Vertical);
    layout->setAlign(FlexAlign::Center);
    layout->setGap(gap);
    return layout;
  }

  void addLabel(Flex& parent, std::string_view text, float size, ColorRole role) {
    auto label = std::make_unique<Label>();
    label->setText(text);
    label->setFontSize(size);
    label->setColor(colorSpecFromRole(role));
    parent.addChild(std::move(label));
  }

  int preview(bool startChecked) {
    WaylandConnection connection;
    if (!connection.connect()) {
      return 1;
    }

    GlSharedContext graphics;
    graphics.initialize(connection.display());
    RenderContext renderer;
    renderer.initialize(graphics);
    AnimationManager animations;
    auto root = column(16);
    root->setFill(colorSpecFromRole(ColorRole::Surface));
    root->setJustify(FlexJustify::Center);
    root->setPadding(16);
    root->setAnimationManager(&animations);
    addLabel(*root, "Awakening", 32, ColorRole::OnSurface);
    auto row = std::make_unique<Flex>();
    row->setGap(16);
    std::array<AwakeningToggle*, 4> controls{};
    std::size_t i = 0;
    for (const auto variant : {AwakeningVariant::Horizontal, AwakeningVariant::Radial}) {
      auto card = column(10);
      card->setFill(colorSpecFromRole(ColorRole::SurfaceContainer));
      card->setBorder(colorSpecFromRole(ColorRole::OutlineVariant), 1);
      card->setRadius(16);
      card->setMinWidth(240);
      card->setPadding(14, 12);
      addLabel(
          *card, variant == AwakeningVariant::Horizontal ? "Horizontal switch" : "Radial toggle", 16,
          ColorRole::OnSurface
      );
      for (const bool enlarged : {true, false}) {
        auto control = std::make_unique<AwakeningToggle>(variant);
        if (enlarged) {
          control->setDimensions({.height = 104, .travel = 88, .glyphSize = 96});
        }
        control->setCheckedImmediate(startChecked);
        controls[i++] = control.get();
        card->addChild(std::move(control));
        addLabel(*card, enlarged ? "Enlarged" : "Compact", 13, ColorRole::OnSurfaceVariant);
      }
      row->addChild(std::move(card));
    }
    root->addChild(std::move(row));
    addLabel(
        *root, "Tab to focus · Space or Enter to toggle · D to disable · Esc to close", 13, ColorRole::OnSurfaceVariant
    );

    InputDispatcher input;
    ToplevelSurface surface(connection);
    surface.setRenderContext(&renderer);
    surface.setAnimationManager(&animations);
    surface.setSceneRoot(root.get());
    input.setSceneRoot(root.get());
    input.setCursorShapeCallback([&](std::uint32_t serial, std::uint32_t shape) {
      connection.setCursorShape(serial, shape);
    });
    surface.setConfigureCallback([&](std::uint32_t, std::uint32_t) { surface.requestLayout(); });
    surface.setPrepareFrameCallback([&](bool, bool layout) {
      if (layout) {
        root->arrange(
            surface.renderTarget().renderer(),
            {0, 0, static_cast<float>(surface.width()), static_cast<float>(surface.height())}
        );
      }
    });

    bool closed = false;
    bool enabled = true;
    surface.setClosedCallback([&] { closed = true; });
    connection.setPointerEventCallback([&](const PointerEvent& event) {
      if (event.surface != surface.wlSurface()) {
        return;
      }
      const auto x = static_cast<float>(event.sx);
      const auto y = static_cast<float>(event.sy);
      switch (event.type) {
      case PointerEvent::Type::Enter:
        input.pointerEnter(x, y, event.serial);
        break;
      case PointerEvent::Type::Leave:
        input.pointerLeave();
        break;
      case PointerEvent::Type::Motion:
        input.pointerMotion(x, y, event.serial);
        break;
      case PointerEvent::Type::Button:
        input.pointerButton(x, y, event.button, event.pressed, event.serial, event.time, event.touch);
        break;
      case PointerEvent::Type::Axis:
        break;
      }
    });
    connection.setKeyboardEventCallback([&](const KeyboardEvent& key) {
      if (key.pressed && !key.repeat) {
        if (KeySymbol::isEscape(key.sym)) {
          closed = true;
          return;
        }
        if (KeySymbol::isTab(key.sym)) {
          (void)input.cycleTabFocus(key.sym == XKB_KEY_ISO_Left_Tab || (key.modifiers & KeyMod::Shift) != 0);
          return;
        }
        if (key.sym == XKB_KEY_d && key.modifiers == 0) {
          enabled = !enabled;
          for (auto* control : controls) {
            control->setEnabled(enabled);
          }
          input.syncPointerHover();
          return;
        }
      }
      input.keyEvent(key.sym, key.utf32, key.modifiers, key.pressed, key.preedit, key.repeat);
    });

    if (!surface.initialize(
            nullptr,
            {
                .width = 560,
                .height = 384,
                .minWidth = 540,
                .minHeight = 370,
                .title = "NytheraLib — Awakening preview",
                .appId = "dev.nythera.AwakeningPreview",
            }
        )) {
      return 1;
    }
    surface.setOpaque(true);
    const std::array targets{wayland::DispatchTarget{&connection, "preview"}};
    while (!closed) {
      const auto result =
          wayland::dispatchUntil(targets, std::chrono::steady_clock::now() + std::chrono::hours(1), [&] {
            if (!closed) {
              Surface::drainPendingFrameWork();
              Surface::drainPendingRenders();
            }
            return closed;
          });
      if (result.status != wayland::DispatchStatus::Completed && result.status != wayland::DispatchStatus::TimedOut) {
        std::println(stderr, "{}", result.error);
        return 1;
      }
    }
    input.setSceneRoot(nullptr);
    surface.setSceneRoot(nullptr);
    root.reset();
    return 0;
  }

} // namespace

int main(int argc, char** argv) {
  const bool startChecked = argc == 2 && std::string_view(argv[1]) == "--checked";
  if (argc > 1 && !startChecked) {
    std::fputs("Usage: awakening-preview [--checked]\n", stderr);
    return 1;
  }
  try {
    return preview(startChecked);
  } catch (const std::exception& error) {
    std::println(stderr, "{}", error.what());
    return 1;
  }
}
