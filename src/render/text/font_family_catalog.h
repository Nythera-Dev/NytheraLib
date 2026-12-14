#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace nythera::text {

  // Parses `fc-list : family` output into unescaped families, deduplicated and sorted
  // case-insensitively.
  [[nodiscard]] std::vector<std::string> parseFontFamilyList(std::string_view output);

  // Installed font families, deduplicated and sorted case-insensitively. Discovered once via
  // `fc-list` and cached for the process lifetime.
  [[nodiscard]] const std::vector<std::string>& discoverFontFamilies();

} // namespace nythera::text
