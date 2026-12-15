#pragma once

#include "theme/wallpaper_palette_decoder.h"

namespace nythera::theme {

  [[nodiscard]] std::optional<GeneratedPalette>
  decodeWallpaperPalette(const std::string& path, Scheme scheme);

} // namespace nythera::theme
