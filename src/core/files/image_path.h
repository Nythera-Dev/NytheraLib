#pragma once

#include "util/string_utils.h"

#include <filesystem>

namespace nythera::files {
  [[nodiscard]] inline bool isSvgPath(const std::filesystem::path& path) {
    const auto extension = StringUtils::toLower(path.extension().string());
    return extension == ".svg" || extension == ".svgz";
  }
} // namespace nythera::files
