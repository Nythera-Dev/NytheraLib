# UI and Rendering

NytheraLib provides the Wayland/EGL rendering backend, scene graph, layout containers, text/glyph renderers, and reusable UI controls under `src/render/`, `src/ui/`, and `src/wayland/`.

## Scene graph and layout

- **Wayland and EGL**: `src/wayland/` and `src/render/backend/` wrap `xdg-shell`, `wlr-layer-shell`, fractional scaling, input handling, and EGL surface lifecycles. `ToplevelSurface` also provides opt-in per-surface `xdg-decoration-unstable-v1` negotiation (`ToplevelSurfaceConfig::enableDecorationNegotiation`, `ToplevelDecorationPreference`, `ToplevelDecorationMode`, `setDecorationPreference()`, `setDecorationModeCallback()`) and `setMinimized()`.
- **Layout containers**: `Flex` (`ui/controls/flex.h`) and `Box` (`ui/controls/box.h`) with declarative builder helpers in `src/ui/builders.h`.
- **Text and glyphs**: Pango/Cairo handles ordinary UI text, while the FreeType/Cairo glyph renderer powers `NytheraDisplay-Regular.ttf` wordmarks and `nythera-tabler.ttf` icons (`ui/controls/glyph.h`, `ui/controls/label.h`, `ui/controls/fill_label.h`).

## Shared controls

Reusable controls under `src/ui/controls/` include:

- **`StandardToggle`** (`standard_toggle.h`) — standard horizontal toggle with left-aligned label, right-aligned switch, unified pointer target, and keyboard focus.
- **`AwakeningToggle`** (`awakening_toggle.h`) — optional animated glyph toggle (horizontal and radial variants) with configurable dimensions and duration; previewable standalone with:

  ```sh
  meson compile -C build-debug awakening-preview
  NYTHERA_LIB_ASSETS_DIR="$PWD/assets" ./build-debug/awakening-preview
  ```

- **`VirtualGridView` & `VirtualGridAdapter`** (`virtual_grid_view.h`), **`GridView`** (`grid_view.h`), **`Input`** (`input.h`), **`Button`** (`button.h`, including opt-in transparent-background `Primary` foreground hover via `useForegroundHover()`), **`RangeSlider`** (`range_slider.h`), **`Ring`** (`ring.h`), **`MarkdownView`** (`markdown_view.h`), **`ColorPicker`** (`color_picker.h`), **`ContextMenu`** (`context_menu.h`), and **`CalendarView`** (`calendar_view.h`).

## Deferred callback ownership

Two public UI interfaces intentionally accept callbacks by value so consumers can move ownership into asynchronous operations:

- `TextClipboard::requestClipboardText` — moves the callback into the platform clipboard transfer request (default base implementation invokes it immediately).
- `VirtualGridAdapter::beginInlineEdit` — moves submit and cancel callbacks into an inline row or tile editor (default base implementation returns without creating an editor).
