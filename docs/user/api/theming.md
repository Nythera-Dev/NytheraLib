# Theming and Palettes

NytheraLib owns the shared colour palette model, theme resolution, wallpaper colour extraction, and shared nebula haze rendering used by both Shell and Files.

## Semantic colour roles and palettes

`src/theme/` defines semantic colour roles (`color.h`, `palette.h`, `contrast.h`) rather than hard-coded per-widget colours:

- **`builtin_palettes.h`** — bundled palette definitions (including the default `nythera` palette).
- **`custom_palettes.h` & `community_palettes.h`** — loads user palettes from `~/.config/nythera/shared/palettes/` and downloaded palettes from `~/.local/state/nythera/shared/community-palettes/`.
- **`fixed_palette_json.h`** — parses and exports Palette JSON (supporting format version 2 role names alongside format 1 compatibility).

## Wallpaper colour extraction and `ThemeService`

`nythera-theme` resolves palettes from an application’s `AppearanceProvider` and notifies consumers of changes. `ThemeService` accepts optional download and wallpaper decoding callbacks. Applications can use local palettes without linking Network or GUI. Shell owns mode-changing commands, wallpaper palette saving and IPC.

## Shared nebula haze

`src/render/animation/surface_haze.*` and `src/render/programs/nebula_glsl.h` implement the shared dark crimson and charcoal atmospheric haze shader, opted into per surface by Shell and Files without forcing haze onto ordinary bars or dialogs.
