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

- **`VirtualGridView` & `VirtualGridAdapter`** (`virtual_grid_view.h`), **`VirtualListView` & `VirtualListAdapter` / `VirtualListInputAdapter`** (`virtual_list_view.h`), **`GridView`** (`grid_view.h`), **`Input`** (`input.h`), **`Button`** (`button.h`, including opt-in transparent-background `Primary` foreground hover via `useForegroundHover()`), **`RangeSlider`** (`range_slider.h`), **`Ring`** (`ring.h`), **`MarkdownView`** (`markdown_view.h`), **`ColorPicker`** (`color_picker.h`), **`ContextMenu`** (`context_menu.h`), **`ApplicationMenuBar`** (`application_menu_bar.h`), and **`CalendarView`** (`calendar_view.h`).

## Practical application baseline

Desktop applications (such as Nythera Files) opt into the embedded control baseline at startup via `Style::setEmbeddedControls(true)`. Nythera Shell opts out of embedded controls and retains standalone pill/surface styling.

- **Embedded actions & navigation rows**: `Button::useEmbeddedAction()` and `Button::useJoinedAction()` configure compact embedded action buttons; `Button::useNavigationRow(icon, muted)` configures `ButtonVariant::Ghost` sidebar rows with `PrimaryContainer` (`0.42F` alpha) active selection and optional `OnSurfaceVariant` muted labels.
- **Joined action rows**: `JoinedActionRow` (`joined_action_row.h`) groups `Secondary`, `Primary`, and `DestructiveEndCap` actions into a shared capsule footer or toolbar cluster.
- **Embedded `Select` & compact settings toggles**: `Select` honours `Style::embeddedControls()`; `ui::makeSettingsToggle()` (`settings_layout.h`) creates `StandardToggleSize::Compact` (`40x22`) horizontal toggles with pointer-release focus retention disabled by default.
- **Menu bar switching**: `ApplicationMenuBar::menuCount()`, `menuAtScenePoint()`, and `switchMenuAtScenePoint()` support hover-switching between top-level menus while another menu popup is already open.
- **Virtual list secondary-button routing**: `VirtualListView` routes `BTN_LEFT`, `BTN_MIDDLE`, and `BTN_RIGHT` slot pointer events to `VirtualListInputAdapter::onPointerEvent()`, while plain `VirtualListAdapter` consumers remain left-button-only.
- **Detached window surfaces**: `ui::applyDetachedWindowSurface()` (`settings_layout.h`) applies `ColorRole::SurfaceContainerLow` with `detachedPanelBackgroundOpacityForTransparencyMode()`, `Style::scaledRadiusMd()`, child clipping, and scaled padding.

See also [Shared UI Controls](../../../nythera-knowledge-base/shared/ui-controls.md) and [Shared Typography](../../../nythera-knowledge-base/shared/design-language.md#shared-typography) in the Nythera Knowledge Base.

## Deferred callback ownership

Two public UI interfaces intentionally accept callbacks by value so consumers can move ownership into asynchronous operations:

- `TextClipboard::requestClipboardText` — moves the callback into the platform clipboard transfer request (default base implementation invokes it immediately).
- `VirtualGridAdapter::beginInlineEdit` — moves submit and cancel callbacks into an inline row or tile editor (default base implementation returns without creating an editor).
