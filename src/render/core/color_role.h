#pragma once

#include <array>
#include <cstdint>
#include <string_view>

enum class ColorRole : std::uint8_t {
  Primary,
  OnPrimary,
  PrimaryContainer,
  OnPrimaryContainer,
  Secondary,
  OnSecondary,
  SecondaryContainer,
  OnSecondaryContainer,
  Tertiary,
  OnTertiary,
  TertiaryContainer,
  OnTertiaryContainer,
  Error,
  OnError,
  ErrorContainer,
  OnErrorContainer,
  Surface,
  OnSurface,
  OnSurfaceVariant,
  SurfaceContainerLow,
  SurfaceContainer,
  SurfaceContainerHigh,
  SurfaceContainerHighest,
  OutlineVariant,
  Shadow,
  Scrim,
  Hover,
  OnHover,
};

struct ColorRoleToken {
  ColorRole role;
  std::string_view token;
};

inline constexpr std::array<ColorRoleToken, 28> kColorRoleTokens = {{
    {ColorRole::Primary, "primary"},
    {ColorRole::OnPrimary, "on_primary"},
    {ColorRole::PrimaryContainer, "primary_container"},
    {ColorRole::OnPrimaryContainer, "on_primary_container"},
    {ColorRole::Secondary, "secondary"},
    {ColorRole::OnSecondary, "on_secondary"},
    {ColorRole::SecondaryContainer, "secondary_container"},
    {ColorRole::OnSecondaryContainer, "on_secondary_container"},
    {ColorRole::Tertiary, "tertiary"},
    {ColorRole::OnTertiary, "on_tertiary"},
    {ColorRole::TertiaryContainer, "tertiary_container"},
    {ColorRole::OnTertiaryContainer, "on_tertiary_container"},
    {ColorRole::Error, "error"},
    {ColorRole::OnError, "on_error"},
    {ColorRole::ErrorContainer, "error_container"},
    {ColorRole::OnErrorContainer, "on_error_container"},
    {ColorRole::Surface, "surface"},
    {ColorRole::OnSurface, "on_surface"},
    {ColorRole::OnSurfaceVariant, "on_surface_variant"},
    {ColorRole::SurfaceContainerLow, "surface_container_low"},
    {ColorRole::SurfaceContainer, "surface_container"},
    {ColorRole::SurfaceContainerHigh, "surface_container_high"},
    {ColorRole::SurfaceContainerHighest, "surface_container_highest"},
    {ColorRole::OutlineVariant, "outline_variant"},
    {ColorRole::Shadow, "shadow"},
    {ColorRole::Scrim, "scrim"},
    {ColorRole::Hover, "hover"},
    {ColorRole::OnHover, "on_hover"},
}};
