#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace nythera::files {

  enum class SizeUnitFormat : std::uint8_t { Binary, Decimal };

  enum class DateTimeFormat : std::uint8_t { Adaptive, Relative, Locale, Iso, Custom };

  inline constexpr std::string_view kDefaultCustomDateFormat = "%Y-%m-%d %H:%M";

  struct ScaledByteSize {
    double value = 0.0;
    std::string_view unit;
    std::size_t unitIndex = 0;
  };

  struct FileDisplayFormat {
    SizeUnitFormat sizeUnits = SizeUnitFormat::Binary;
    DateTimeFormat dateFormat = DateTimeFormat::Iso;
    std::string customDateFormat{kDefaultCustomDateFormat};

    bool operator==(const FileDisplayFormat&) const = default;
  };

  [[nodiscard]] bool dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat format) noexcept;

  [[nodiscard]] bool isValidCustomDateFormat(std::string_view fmt) noexcept;

  /// Scales a byte count into binary (1024-based) or decimal (1000-based) units up to maxUnitIndex
  /// (0=B .. 6=EiB/EB).
  [[nodiscard]] ScaledByteSize scaleByteSize(
      std::uint64_t bytes,
      SizeUnitFormat units = SizeUnitFormat::Binary,
      std::size_t maxUnitIndex = 6
  ) noexcept;

  /// Rounds a scaled size to 1 decimal below 10 and whole units at or above 10.
  [[nodiscard]] ScaledByteSize
  compactByteSize(std::uint64_t bytes, SizeUnitFormat units = SizeUnitFormat::Binary) noexcept;

  /// Formats a compact size, omitting ".0" for whole numbers.
  [[nodiscard]] std::string
  formatCompactByteSize(std::uint64_t bytes, SizeUnitFormat units = SizeUnitFormat::Binary);

  /// Formats a size with 0 decimals for bytes and 1 decimal for larger units up to maxUnitIndex.
  [[nodiscard]] std::string formatFixedByteSize(
      std::uint64_t bytes,
      SizeUnitFormat units = SizeUnitFormat::Binary,
      std::size_t maxUnitIndex = 4
  );

  /// Formats a size up to maxUnitIndex, rounding bytes or values >= 10 to whole units and < 10 to 1
  /// decimal.
  [[nodiscard]] std::string formatAdaptiveByteSize(
      std::uint64_t bytes,
      SizeUnitFormat units = SizeUnitFormat::Binary,
      std::size_t maxUnitIndex = 5
  );

  [[nodiscard]] std::string formatByteSize(
      std::uint64_t bytes,
      SizeUnitFormat units = SizeUnitFormat::Binary,
      bool fixedOneDecimal = false
  );

  [[nodiscard]] std::string formatUnixTimestamp(
      std::int64_t unixSeconds,
      const FileDisplayFormat& format,
      std::int64_t nowSeconds
  );

  [[nodiscard]] std::string
  formatUnixTimestamp(std::int64_t unixSeconds, const FileDisplayFormat& format);

  [[nodiscard]] std::string formatFileTimestamp(
      const std::filesystem::file_time_type& time,
      const FileDisplayFormat& format,
      std::optional<std::int64_t> nowSeconds = std::nullopt
  );

} // namespace nythera::files
