#include "render/wallpaper_palette_decoder.h"

#include "core/log.h"
#include "core/scoped_timer.h"
#include "theme/image_loader.h"
#include "theme/palette_generator.h"

#include <utility>

namespace nythera::theme {

  namespace {
    constexpr auto kLog = Logger("theme");
  } // namespace

  // Pure and thread-safe: runs on the wallpaper palette worker as well as the main thread.
  std::optional<GeneratedPalette> decodeWallpaperPalette(const std::string& path, Scheme scheme) {
    profiling::StopWatch loadWatch;
    auto image = loadAndResize(path, scheme);
    if (profiling::enabled()) {
      kLog.info("theme: wallpaper load+resize: {:.1F} ms", loadWatch.elapsedMs());
    }
    if (!image) {
      kLog.warn("failed to load wallpaper '{}': {}", path, image.error());
      return std::nullopt;
    }
    profiling::StopWatch genWatch;
    auto generated = generate(image->rgb, scheme);
    if (profiling::enabled()) {
      kLog.info("theme: wallpaper palette generate: {:.1F} ms", genWatch.elapsedMs());
    }
    if (!generated) {
      kLog.warn("failed to generate palette from wallpaper: {}", generated.error());
      return std::nullopt;
    }
    return std::move(*generated);
  }

} // namespace nythera::theme
