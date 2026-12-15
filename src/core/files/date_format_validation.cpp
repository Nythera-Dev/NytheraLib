#include "core/files/date_format_validation.h"

#include "util/string_utils.h"

#include <algorithm>

namespace nythera::files {
  bool isValidCustomDateFormat(std::string_view fmt) noexcept {
    const auto trimmed = StringUtils::trim(fmt);
    if (trimmed.empty() || fmt.size() > 128)
      return false;
    return std::ranges::all_of(fmt, [](unsigned char ch) { return ch >= 0x20U && ch != 0x7fU; });
  }
} // namespace nythera::files
