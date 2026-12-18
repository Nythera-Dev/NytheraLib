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

Bind the frame clock once with `surface.setAnimationManager(&animations)` and the root with `surface.setSceneRoot(root)` in either order. Descendants inherit the clock, including later insertions. Detach before disposing the clock. Reserve explicit node clocks for independently driven subtrees.

```cpp
auto filter = std::make_unique<Segmented>();
filter->addOption("All");
filter->addOption("Favourites");
filter->setSelectedIndexSilently(savedIndex);
filter->setOnChange(onFilterChanged);
```

Embedded `Segmented` animates pill position and width together over 180 ms EaseOutCubic. Disable individual options with `setOptionEnabled`. For binary choices, use `StandardToggle` or `Checkbox`. Use `RadioButton` for a choice within an application-bound group. The controls own mark, tint, rim and glow transitions. Compact fields use `ui::wrapFormInput` and `ui::FormInputWidth` from `settings_layout.h`.

Use `JoinedActionRow::setActionAvailability(*button, JoinedActionRow::Availability::Hidden)` for retracting leading actions. Use `Disabled` to retain the slot and `Enabled` to restore it. The row owns the split menu and spacing transition.

Files and Resonance call `Style::setEmbeddedControls(true)` before constructing controls. Shell currently retains the standalone default. This setting affects construction and layout across the process. Do not switch it between views.

- **Embedded actions & navigation rows**: `Button::useEmbeddedAction(icon)` gives a standalone action a flat icon and label, including actions in result rows. Reserve `Button::useJoinedAction()` for a shared capsule. `Button::useNavigationRow(icon, muted)` configures `ButtonVariant::Ghost` sidebar rows with `PrimaryContainer` (`0.42F` alpha) active selection and optional `OnSurfaceVariant` muted labels.
- **Joined action rows**: `JoinedActionRow` (`joined_action_row.h`) groups `Secondary`, `Primary`, and `DestructiveEndCap` actions into a shared capsule footer or toolbar cluster.
- **Embedded `Select` & compact settings toggles**: `Select` honours `Style::embeddedControls()`; `ui::makeSettingsToggle()` (`settings_layout.h`) creates `StandardToggleSize::Compact` (`40x22`) horizontal toggles with pointer-release focus retention disabled by default.
- **Menu bar switching**: `ApplicationMenuBar::menuCount()`, `menuAtScenePoint()`, and `switchMenuAtScenePoint()` support hover-switching between top-level menus while another menu popup is already open.
- **Virtual list secondary-button routing**: `VirtualListView` routes `BTN_LEFT`, `BTN_MIDDLE`, and `BTN_RIGHT` slot pointer events to `VirtualListInputAdapter::onPointerEvent()`, while plain `VirtualListAdapter` consumers remain left-button-only.
- **Detached window surfaces**: `ui::applyDetachedWindowSurface()` (`settings_layout.h`) applies `ColorRole::SurfaceContainerLow` with `detachedPanelBackgroundOpacityForTransparencyMode()`, `Style::scaledRadiusMd()`, child clipping, and scaled padding.

See also [Shared UI Controls](https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/shared/ui-controls.md) and [Shared Typography](https://github.com/Nythera-Dev/NytheraKnowledgeBase/blob/main/shared/design-language.md#shared-typography) in the Nythera Knowledge Base.

## Deferred callback ownership

Two public UI interfaces intentionally accept callbacks by value so consumers can move ownership into asynchronous operations:

- `TextClipboard::requestClipboardText` — moves the callback into the platform clipboard transfer request (default base implementation invokes it immediately).
- `VirtualGridAdapter::beginInlineEdit` — moves submit and cancel callbacks into an inline row or tile editor (default base implementation returns without creating an editor).


### Detached windows

Use `ui::DetachedWindowHost` from `ui/window/detached_window_host.h` for secondary native windows. Pass the application's connection, render context and animation clock, then call `open(parent, config, fallbackWidth, fallbackHeight)`. The host chooses the parent output and constrains the preferred size and minimums using logical geometry. Bind the root through `setSceneRoot`. For client resize targets, call `addResizeEdges` during scene construction and `layoutResizeEdges` during arrangement. Use `ui::applyPropertiesWindowSurface` for Properties and `ui::PropertiesPageTransition` for its multi-page slide, fade and underline.

Load and save geometry in the application's own state store using role-specific keys and the codec in `ui/window/window_size.h`. Handle unsaved changes, input routing, popup ownership and close policy in the consumer. Clear the input and surface roots before destroying their scene while retaining the animation clock until teardown.

### Shared browser views (`ui/views/`)

- **`ui::PaneDivider`** (`ui/views/pane_divider.h`): Resizable split-pane divider with hover/drag `Primary` highlight, `ew-resize` cursor, leading/trailing pane support, and width clamping.
- **`ui::SidebarSection` & `ui::makeSidebarNavRow`** (`ui/views/sidebar_pane.h`): Collapsible sidebar sections/subsections (`makeSidebarSection`), navigation rows (`makeSidebarNavRow` over `Button::useNavigationRow`), `styleSidebarPane`, and `makeSidebarInsertionLine`.
- **`ui::TableHeader` & `ui::TableColumnLayout`** (`ui/views/table_header.h`): Sortable, resizable, reorderable column headers with drag-never-sorts guard, double-click auto-fit, horizontal `Scrollbar` sync, adaptive primary-column fill/compression, and proportional flex-weighted columns.
- **`ui::ViewSelectionController` & `ui::applyViewRowState`** (`ui/views/view_selection.h`): Pointer/keyboard multi-selection controller over `ListSelection` and shared row state styling (`PrimaryContainer` + `#FFFFFF` when selected, `Hover` + `OnHover` when hovered).
- **`ui::PreviewPaneFrame` & `ui::buildPreviewDetails`** (`ui/views/preview_pane_frame.h`): Shared docked preview/inspector container with `SectionHeading` title, close button, `ScrollView` body, empty state, optional footer, and two-column key-value detail grid.
- **`VirtualListView::ensureIndexVisible` & `contentViewportWidth`** (`ui/controls/virtual_list_view.h`): Minimal scroll-into-view and content viewport width query.

### Shared settings (`ui/settings/`)

- **`ui::SettingsFrame`** (`ui/settings/settings_frame.h`): Two-pane Settings layout supporting flat category lists or collapsible sidebar groups (`ui::makeSidebarSection` with `kSidebarSubmenuIndent` = 16 px, `kSidebarGroupGap` = 10 px, `submenu = true` regular-weight caption rows, and resizable `kSettingsSidebarDefaultWidth` = 260 px sidebar via `ui::PaneDivider`), global search `Input`, animated mutually exclusive `Segmented` section selector (`setEmbeddedStyle(true)`), status/temporary-reveal banners, and scrollable content with post-layout `scrollToTarget`.
- **`ui::SettingsDisclosureState` & `ui::addSettingsCollapsibleCard`** (`ui/settings/settings_disclosure.h`): Independent multi-group disclosure tracking (`DefaultExpanded` or `DefaultFirstOrAll`) and collapsible card builder.
- **`ui::SettingsSearchIndex`** (`ui/settings/settings_search.h`): UTF-8 case-folded search index supporting `showAdvanced`, `modifiedOnly`, and relevance ranking.
- **`ui::SettingsNavigationController` & `ui::makeSettingsRelatedLinksRow`** (`ui/settings/settings_navigation.h`): Deep-link navigation across categories/sections/groups with temporary Advanced reveal (without mutating saved filter preferences) and related-settings link rows.
