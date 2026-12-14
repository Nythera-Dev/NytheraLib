#include "core/files/file_display_format.h"

#include "i18n/i18n.h"
#include "time/time_format.h"
#include "util/string_utils.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <ctime>
#include <format>
#include <iomanip>
#include <sstream>

namespace nythera::files {

  namespace {
    std::string formatIsoLocalTm(const std::tm& tm) {
      auto formatted = formatStrftime("%Y-%m-%d %H:%M", tm);
      return formatted.empty() ? i18n::tr("time.file.unknown") : formatted;
    }

    std::optional<std::chrono::sys_days> localCalendarDay(const std::tm& tm) noexcept {
      const auto ymd = std::chrono::year{tm.tm_year + 1900}
          / std::chrono::month{static_cast<unsigned>(tm.tm_mon + 1)}
          / std::chrono::day{static_cast<unsigned>(tm.tm_mday)};
      if (!ymd.ok())
        return std::nullopt;
      return std::chrono::sys_days{ymd};
    }

    std::string formatRelativeOffset(std::int64_t diffSeconds) {
      const bool future = diffSeconds < 0;
      const std::int64_t absSeconds = future ? -diffSeconds : diffSeconds;
      if (absSeconds < 60)
        return i18n::tr("time.file.just-now");

      std::string span;
      if (absSeconds < 3600) {
        span = i18n::trp("time.file.minute", static_cast<long>(absSeconds / 60));
      } else if (absSeconds < 86400) {
        span = i18n::trp("time.file.hour", static_cast<long>(absSeconds / 3600));
      } else if (absSeconds < 30 * 86400) {
        span = i18n::trp("time.file.day", static_cast<long>(absSeconds / 86400));
      } else if (absSeconds < 365 * 86400) {
        span = i18n::trp("time.file.month", static_cast<long>(absSeconds / (30 * 86400)));
      } else {
        span = i18n::trp("time.file.year", static_cast<long>(absSeconds / (365 * 86400)));
      }
      return future ? i18n::tr("time.file.in", "span", span)
                    : i18n::tr("time.file.ago", "span", span);
    }
  } // namespace

  bool dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat format) noexcept {
    return format == DateTimeFormat::Adaptive || format == DateTimeFormat::Relative;
  }

  bool isValidCustomDateFormat(std::string_view fmt) noexcept {
    const auto trimmed = StringUtils::trim(fmt);
    if (trimmed.empty() || fmt.size() > 128)
      return false;
    return std::ranges::all_of(fmt, [](unsigned char ch) { return ch >= 0x20U && ch != 0x7fU; });
  }

  ScaledByteSize
  scaleByteSize(std::uint64_t bytes, SizeUnitFormat units, std::size_t maxUnitIndex) noexcept {
    constexpr std::array<std::string_view, 7>
        kBinaryUnits{"B", "KiB", "MiB", "GiB", "TiB", "PiB", "EiB"};
    constexpr std::array<std::string_view, 7>
        kDecimalUnits{"B", "kB", "MB", "GB", "TB", "PB", "EB"};
    const auto& labels = units == SizeUnitFormat::Decimal ? kDecimalUnits : kBinaryUnits;
    const double base = units == SizeUnitFormat::Decimal ? 1000.0 : 1024.0;
    const std::size_t limit = maxUnitIndex < labels.size() ? maxUnitIndex : labels.size() - 1;

    auto value = static_cast<double>(bytes);
    std::size_t index = 0;
    while (value >= base && index < limit) {
      value /= base;
      ++index;
    }
    return {value, labels[index], index};
  }

  ScaledByteSize compactByteSize(std::uint64_t bytes, SizeUnitFormat units) noexcept {
    auto scaled = scaleByteSize(bytes, units, 6);
    if (scaled.value >= 10.0)
      scaled.value = std::round(scaled.value);
    else
      scaled.value = std::round(scaled.value * 10.0) / 10.0;
    return scaled;
  }

  std::string formatCompactByteSize(std::uint64_t bytes, SizeUnitFormat units) {
    const auto scaled = compactByteSize(bytes, units);
    std::ostringstream out;
    out
        << std::fixed
        << std::setprecision(scaled.value == std::round(scaled.value) ? 0 : 1)
        << scaled.value
        << ' '
        << scaled.unit;
    return out.str();
  }

  std::string
  formatFixedByteSize(std::uint64_t bytes, SizeUnitFormat units, std::size_t maxUnitIndex) {
    const auto scaled = scaleByteSize(bytes, units, maxUnitIndex);
    std::ostringstream out;
    out
        << std::fixed
        << std::setprecision(scaled.unitIndex == 0 ? 0 : 1)
        << scaled.value
        << ' '
        << scaled.unit;
    return out.str();
  }

  std::string
  formatAdaptiveByteSize(std::uint64_t bytes, SizeUnitFormat units, std::size_t maxUnitIndex) {
    const auto scaled = scaleByteSize(bytes, units, maxUnitIndex);
    std::ostringstream out;
    if (scaled.unitIndex == 0 || scaled.value >= 10.0)
      out << static_cast<std::uint64_t>(std::llround(scaled.value)) << ' ' << scaled.unit;
    else
      out << std::fixed << std::setprecision(1) << scaled.value << ' ' << scaled.unit;
    return out.str();
  }

  std::string formatByteSize(std::uint64_t bytes, SizeUnitFormat units, bool fixedOneDecimal) {
    const auto scaled = scaleByteSize(bytes, units, 6);
    std::ostringstream out;
    if (scaled.unitIndex == 0) {
      out << static_cast<std::uint64_t>(std::llround(scaled.value)) << ' ' << scaled.unit;
    } else {
      out
          << std::fixed
          << std::setprecision((fixedOneDecimal || scaled.value < 10.0) ? 1 : 0)
          << scaled.value
          << ' '
          << scaled.unit;
    }
    return out.str();
  }

  std::string formatUnixTimestamp(
      std::int64_t unixSeconds,
      const FileDisplayFormat& format,
      std::int64_t nowSeconds
  ) {
    const auto targetRaw = static_cast<std::time_t>(unixSeconds);
    std::tm targetTm{};
    if (localtime_r(&targetRaw, &targetTm) == nullptr)
      return i18n::tr("time.file.unknown");

    switch (format.dateFormat) {
    case DateTimeFormat::Iso:
      return formatIsoLocalTm(targetTm);
    case DateTimeFormat::Locale: {
      auto formatted = formatStrftime("%x %X", targetTm);
      return formatted.empty() ? formatIsoLocalTm(targetTm) : formatted;
    }
    case DateTimeFormat::Custom: {
      if (isValidCustomDateFormat(format.customDateFormat)) {
        auto formatted = formatLocalUnixTime(unixSeconds, format.customDateFormat);
        if (!formatted.empty())
          return formatted;
      }
      return formatIsoLocalTm(targetTm);
    }
    case DateTimeFormat::Adaptive: {
      const std::int64_t diff = nowSeconds - unixSeconds;
      if (diff >= 0 && diff < 60)
        return i18n::tr("time.file.just-now");
      if (diff >= 60 && diff < 3600)
        return i18n::tr(
            "time.file.ago",
            "span",
            i18n::trp("time.file.minute", static_cast<long>(diff / 60))
        );

      const auto nowRaw = static_cast<std::time_t>(nowSeconds);
      std::tm nowTm{};
      if (localtime_r(&nowRaw, &nowTm) != nullptr) {
        const auto targetDay = localCalendarDay(targetTm);
        const auto nowDay = localCalendarDay(nowTm);
        if (targetDay && nowDay) {
          const auto timePart = formatStrftime("%H:%M", targetTm);
          if (*targetDay == *nowDay)
            return timePart.empty() ? formatIsoLocalTm(targetTm)
                                    : i18n::tr("time.file.today-at", "time", timePart);
          if (*targetDay == *nowDay - std::chrono::days{1})
            return timePart.empty() ? formatIsoLocalTm(targetTm)
                                    : i18n::tr("time.file.yesterday-at", "time", timePart);
        }
      }
      return formatIsoLocalTm(targetTm);
    }
    case DateTimeFormat::Relative:
      return formatRelativeOffset(nowSeconds - unixSeconds);
    }
    return formatIsoLocalTm(targetTm);
  }

  std::string formatUnixTimestamp(std::int64_t unixSeconds, const FileDisplayFormat& format) {
    const auto nowSeconds = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::system_clock::now().time_since_epoch()
    )
                                .count();
    return formatUnixTimestamp(unixSeconds, format, nowSeconds);
  }

  std::string formatFileTimestamp(
      const std::filesystem::file_time_type& time,
      const FileDisplayFormat& format,
      std::optional<std::int64_t> nowSeconds
  ) {
    if (time == std::filesystem::file_time_type{})
      return i18n::tr("time.file.unknown");
    const auto systemNow = std::chrono::system_clock::now();
    const auto fileNow = std::filesystem::file_time_type::clock::now();
    const auto systemTime = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
        time - fileNow + systemNow
    );
    const auto unixSeconds =
        std::chrono::duration_cast<std::chrono::seconds>(systemTime.time_since_epoch()).count();
    if (nowSeconds.has_value())
      return formatUnixTimestamp(unixSeconds, format, *nowSeconds);
    return formatUnixTimestamp(
        unixSeconds,
        format,
        std::chrono::duration_cast<std::chrono::seconds>(systemNow.time_since_epoch()).count()
    );
  }

} // namespace nythera::files
