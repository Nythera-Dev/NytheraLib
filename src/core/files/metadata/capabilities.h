#pragma once

#include <filesystem>
#include <string>

namespace nythera::metadata {
  // Checks decoder dispatch from a known file type and name without opening the file.
  [[nodiscard]] bool
  supportsExtendedMetadata(const std::filesystem::path& path, const std::string& mime);
} // namespace nythera::metadata
