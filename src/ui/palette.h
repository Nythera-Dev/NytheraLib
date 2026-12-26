#pragma once

#include "render/core/color.h"
#include "render/core/color_role.h"
#include "ui/signal.h"
#include "ui/style.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string_view>

[[nodiscard]] constexpr Color clearColor() noexcept { return rgba(0.0F, 0.0F, 0.0F, 0.0F); }

struct ColorSpec {
  std::optional<ColorRole> role;
  Color fixed = clearColor();
  float alpha = 1.0F;
};

constexpr bool operator==(const ColorSpec& a, const ColorSpec& b) noexcept {
  return a.role == b.role && a.fixed == b.fixed && a.alpha == b.alpha;
}

[[nodiscard]] constexpr ColorSpec clearColorSpec() noexcept {
  return ColorSpec{.role = std::nullopt, .fixed = clearColor(), .alpha = 1.0F};
}

// Multiplies a spec's alpha, keeping any color role intact so theme switches still resolve.
// Distinct from withAlpha(Color, float) in render/core/color.h, which replaces the alpha of an
// already-resolved color and therefore cannot preserve the role.
[[nodiscard]] constexpr ColorSpec scaleAlpha(const ColorSpec& color, float factor) noexcept {
  ColorSpec out = color;
  out.alpha = std::clamp(out.alpha * std::clamp(factor, 0.0F, 1.0F), 0.0F, 1.0F);
  return out;
}

// Runtime UI palette: one color per ColorRole, resolved from the generated theme tokens.
struct Palette {
  Color primary;
  Color onPrimary;
  Color primaryContainer;
  Color onPrimaryContainer;
  Color secondary;
  Color onSecondary;
  Color secondaryContainer;
  Color onSecondaryContainer;
  Color tertiary;
  Color onTertiary;
  Color tertiaryContainer;
  Color onTertiaryContainer;
  Color error;
  Color onError;
  Color errorContainer;
  Color onErrorContainer;
  Color surface;
  Color onSurface;
  Color onSurfaceVariant;
  Color surfaceContainerLow;
  Color surfaceContainer;
  Color surfaceContainerHigh;
  Color surfaceContainerHighest;
  Color outlineVariant;
  Color shadow;
  Color scrim;
  Color hover;
  Color onHover;

  bool operator==(const Palette&) const = default;
};

extern Palette palette;

[[nodiscard]] const Color& colorForRole(const Palette& colors, ColorRole role) noexcept;
[[nodiscard]] const Color& colorForRole(ColorRole role) noexcept;
[[nodiscard]] Color colorForRole(ColorRole role, float alpha) noexcept;
[[nodiscard]] std::optional<ColorRole> colorRoleFromToken(std::string_view token);
// Plugin-facing lookup. Temporarily also accepts the retired `surface_variant` and `outline` roles
// (as surface_container and outline_variant, warning once per name) so third-party plugins keep
// working while they migrate. Remove in 5.5.0 and switch callers back to colorRoleFromToken().
[[nodiscard]] std::optional<ColorRole> colorRoleFromPluginToken(std::string_view token);
[[nodiscard]] std::string_view colorRoleToken(ColorRole role) noexcept;
[[nodiscard]] ColorSpec colorSpecFromRole(ColorRole role, float alpha = 1.0F) noexcept;
[[nodiscard]] ColorSpec fixedColorSpec(const Color& color) noexcept;
[[nodiscard]] Color resolveColorSpec(const ColorSpec& color) noexcept;
[[nodiscard]] bool isLightPalette() noexcept;
// Set by ThemeService from resolved light/dark mode (not inferred from palette colors).
[[nodiscard]] bool isResolvedLightTheme() noexcept;
void setResolvedThemeLight(bool light) noexcept;

void setPalette(const Palette& p);
void setColorForRole(Palette& p, ColorRole role, const Color& color) noexcept;
[[nodiscard]] Palette
applyColorRoleOverrides(Palette base, const std::map<ColorRole, Color>& overrides);

// Snapshot accessor safe to call from non-main threads (e.g. plugin script workers).
[[nodiscard]] Color colorForRoleSnapshot(ColorRole role);

[[nodiscard]] inline ColorSpec scrollbarTrackColor() noexcept {
  return colorSpecFromRole(ColorRole::OutlineVariant, Style::disabledOutlineAlpha);
}
[[nodiscard]] inline ColorSpec scrollbarThumbColor() noexcept {
  constexpr float thumbOpacity = 0.5F;
  return colorSpecFromRole(ColorRole::OnSurfaceVariant, thumbOpacity);
}
[[nodiscard]] inline ColorSpec focusRingColorSpec() noexcept {
  return colorSpecFromRole(ColorRole::Secondary);
}

// Item state colors, see CONTRIBUTING.md "State colors".
struct ItemStateColors {
  ColorSpec fill;
  ColorSpec label;
};

// Fill and label for rows and tiles, whose icons and thumbnails would vanish on a solid accent
// fill: chosen beats hover, and `rest` is the item's own idle look. Draw keyboard focus on top as a
// focusRingColorSpec() border at Style::focusRingWidth, so it shows on every fill.
[[nodiscard]] inline ItemStateColors
itemStateColors(bool chosen, bool hovered, ItemStateColors rest) noexcept {
  if (chosen) {
    return {
        colorSpecFromRole(ColorRole::PrimaryContainer),
        colorSpecFromRole(ColorRole::OnPrimaryContainer),
    };
  }
  if (hovered) {
    return {colorSpecFromRole(ColorRole::Hover), colorSpecFromRole(ColorRole::OnHover)};
  }
  return rest;
}

// Fill and label for the highlighted row of a list where a click runs the item (launcher, menus):
// that row marks where Enter acts and has no other mark, so it gets this fill under its focus ring.
[[nodiscard]] inline ItemStateColors highlightedItemColors() noexcept {
  return {
      colorSpecFromRole(ColorRole::SecondaryContainer),
      colorSpecFromRole(ColorRole::OnSecondaryContainer),
  };
}

// Border for thumbnails and cards, which show state through their outline.
[[nodiscard]] inline ColorSpec itemStateBorder(bool chosen, bool focused, bool hovered) noexcept {
  if (focused) {
    return colorSpecFromRole(ColorRole::Secondary);
  }
  if (chosen) {
    return colorSpecFromRole(ColorRole::Primary);
  }
  if (hovered) {
    return colorSpecFromRole(ColorRole::Hover);
  }
  return colorSpecFromRole(ColorRole::OutlineVariant);
}

// Fired after setPalette() writes. Controls subscribe in their constructor
// and re-apply palette-derived colors to their scene nodes on each emit.
Signal<>& paletteChanged();

// Linearly interpolates each field of two palettes in sRGB space. Used by
// ThemeService to drive smooth cross-fade transitions on theme changes.
Palette lerpPalette(const Palette& a, const Palette& b, float t);
