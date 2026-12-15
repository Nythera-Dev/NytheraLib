#pragma once

#include "theme/palette.h"
#include "theme/scheme.h"

#include <functional>
#include <optional>
#include <string>

namespace nythera::theme {

  // May be called on the wallpaper worker as well as the main thread.
  using WallpaperPaletteDecoder =
      std::function<std::optional<GeneratedPalette>(const std::string&, Scheme)>;

} // namespace nythera::theme
