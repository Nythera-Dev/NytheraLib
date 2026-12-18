#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ui {
  using WindowSize = std::pair<std::uint32_t, std::uint32_t>;

  // Preserve the Files state format. Role keys and storage belong to the application.
  [[nodiscard]] inline std::optional<WindowSize>
  parseWindowSize(std::string_view value, std::uint32_t minWidth, std::uint32_t minHeight) {
    const auto separator = value.find('x');
    if (separator == std::string_view::npos)
      return std::nullopt;

    WindowSize result{};
    const auto* first = value.data();
    const auto* middle = first + separator;
    const auto* end = first + value.size();
    const auto width = std::from_chars(first, middle, result.first);
    const auto height = std::from_chars(middle + 1, end, result.second);
    if (width.ec != std::errc{}
        || width.ptr != middle
        || height.ec != std::errc{}
        || height.ptr != end
        || result.first < std::max(1U, minWidth)
        || result.second < std::max(1U, minHeight))
      return std::nullopt;
    return result;
  }

  [[nodiscard]] inline std::string serializeWindowSize(std::uint32_t width, std::uint32_t height) {
    return std::to_string(width) + "x" + std::to_string(height);
  }

  // The compositor supplies available bounds in logical pixels. Zero denotes an unknown bound.
  [[nodiscard]] inline WindowSize restoredWindowSize(
      std::uint32_t width,
      std::uint32_t height,
      std::uint32_t minWidth,
      std::uint32_t minHeight,
      std::uint32_t availableWidth,
      std::uint32_t availableHeight
  ) {
    const auto fit = [](std::uint32_t requested, std::uint32_t minimum, std::uint32_t available) {
      const auto preferred = std::max({requested, minimum, 1U});
      return available ? std::min(preferred, available) : preferred;
    };
    return {fit(width, minWidth, availableWidth), fit(height, minHeight, availableHeight)};
  }
} // namespace ui
