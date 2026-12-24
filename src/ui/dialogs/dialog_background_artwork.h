#pragma once

#include "core/files/resource_paths.h"
#include "ui/controls/image.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>
#include <string_view>

// A theme-tinted SVG mask. The host sets its position and layering, then
// loads it with the dialog surface's renderer during layout.
class DialogBackgroundArtwork final : public Image {
public:
  DialogBackgroundArtwork(
      std::string_view filename,
      float width,
      float height,
      ColorRole role = ColorRole::Primary
  )
      : m_path(resolvePath(filename)) {
    setHitTestVisible(false);
    setParticipatesInLayout(false);
    setForegroundTint(colorSpecFromRole(role));
    setFrameSize(width, height);
  }

  bool load(Renderer& renderer) {
    const auto targetSize = static_cast<int>(std::ceil(std::max(width(), height())));
    return setSourceFile(renderer, m_path, targetSize);
  }

  [[nodiscard]] const std::string& resolvedPath() const noexcept { return m_path; }

private:
  static std::string resolvePath(std::string_view filename) {
    const std::string relative = "dialogue-window-artwork/" + std::string(filename);
    const auto shared = paths::sharedAssetPath(relative);
    std::error_code ec;
    if (!shared.empty() && std::filesystem::exists(shared, ec) && !ec) {
      return shared.string();
    }
    return paths::assetPath(relative).string();
  }

  std::string m_path;
};
