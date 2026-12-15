#pragma once

#include <string_view>

namespace nythera::files {
  [[nodiscard]] bool isValidCustomDateFormat(std::string_view fmt) noexcept;
} // namespace nythera::files
