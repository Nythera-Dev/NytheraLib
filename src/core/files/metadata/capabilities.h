#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace nythera::metadata {
  // Each extractor library owns one immutable descriptor for the process lifetime.
  struct Extractor;
  using Extractors = std::vector<std::reference_wrapper<const Extractor>>;
  [[nodiscard]] const Extractor& documentExtractor();
  [[nodiscard]] const Extractor& mediaExtractor();
  [[nodiscard]] const Extractor& imageExtractor();

  // Use the same selection as the service. No file is opened.
  [[nodiscard]] bool supportsExtendedMetadata(
      const std::filesystem::path& path,
      const std::string& mime,
      const Extractors& extractors
  );
} // namespace nythera::metadata
