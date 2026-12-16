#include "core/log_file.h"
#include "util/file_utils.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <execinfo.h>
#include <fcntl.h>
#include <filesystem>
#include <glib.h>
#include <mutex>
#include <optional>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

namespace {

  namespace fs = std::filesystem;
  using namespace std::chrono;

  LogLevel gMinLevel = LogLevel::Info;
  LogLevel gDiskMinLevel = LogLevel::Debug;
  FILE* gLogFile = nullptr;
  std::mutex gLogMutex;
  std::string gLogPath;
  std::string gBackupLogPath;
  fs::path gDailyDirectory;
  std::string gDailyPrefix;
  std::string gDailyBuffer;
  year_month_day gDailyDate;
  unsigned gRetentionDays = 0;
  int gDailyDirectoryFd = -1;
  std::uintmax_t gLogSizeBytes = 0;
  std::size_t gBufferedFileLogLines = 0;
  std::chrono::steady_clock::time_point gLastFileFlushAt = std::chrono::steady_clock::now();
  bool gRegisteredExitFlush = false;
  std::atomic<int> gCrashLogFd{-1};

  constexpr std::size_t kMaxLogBytes = 1 * 1024 * 1024; // 1 MB
  constexpr std::size_t kMaxLogLineBytes = 8 * 1024;    // 8 KiB
  constexpr std::size_t kBufferedFileLogFlushLines = 64;
  constexpr auto kBufferedFileLogFlushInterval = std::chrono::milliseconds(500);
  constexpr const char* kLogLevelEnv = "NYTHERA_LOG_LEVEL";

  // Lock the directory inode so each process uses the same lock across rollovers.
  // Keep each batch of complete records under the lock through the disk write.
  class DailyLogLock {
  public:
    DailyLogLock() {
      if (gDailyDirectoryFd < 0)
        return;
      int result;
      do {
        result = flock(gDailyDirectoryFd, LOCK_EX);
      } while (result < 0 && errno == EINTR);
      m_locked = result == 0;
    }
    ~DailyLogLock() {
      if (m_locked)
        (void)flock(gDailyDirectoryFd, LOCK_UN);
    }
    DailyLogLock(const DailyLogLock&) = delete;
    DailyLogLock& operator=(const DailyLogLock&) = delete;

    explicit operator bool() const { return m_locked; }

  private:
    bool m_locked = false;
  };

  struct CappedLogMessage {
    std::string storage;
    std::string_view original;
    bool capped = false;

    [[nodiscard]] std::string_view text() const noexcept {
      return capped ? std::string_view(storage) : original;
    }
  };

  const char* levelTagAnsi(LogLevel level) {
    switch (level) {
    case LogLevel::Debug:
      return "\033[36mDBG\033[0m";
    case LogLevel::Info:
      return "\033[32mINF\033[0m";
    case LogLevel::Warn:
      return "\033[33mWRN\033[0m";
    case LogLevel::Error:
      return "\033[31mERR\033[0m";
    }
    return "???";
  }

  const char* levelTagPlain(LogLevel level) {
    switch (level) {
    case LogLevel::Debug:
      return "DBG";
    case LogLevel::Info:
      return "INF";
    case LogLevel::Warn:
      return "WRN";
    case LogLevel::Error:
      return "ERR";
    }
    return "???";
  }

  std::size_t utf8PrefixBoundary(std::string_view text, std::size_t maxBytes) {
    if (maxBytes >= text.size()) {
      return text.size();
    }

    std::size_t end = maxBytes;
    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U) {
      --end;
    }
    return end;
  }

  std::string truncationSuffix(std::size_t originalBytes) {
    return std::string(" ... [truncated, original=") + std::to_string(originalBytes) + " bytes]";
  }

  CappedLogMessage capMessageForLine(std::string_view msg, std::size_t prefixBytes) {
    CappedLogMessage result;
    result.original = msg;

    if (prefixBytes + 1 >= kMaxLogLineBytes) {
      result.capped = true;
      return result;
    }

    const std::size_t maxMessageBytes = kMaxLogLineBytes - prefixBytes - 1;
    if (msg.size() <= maxMessageBytes) {
      return result;
    }

    result.capped = true;

    std::string suffix = truncationSuffix(msg.size());
    if (suffix.size() > maxMessageBytes) {
      constexpr std::string_view kShortSuffix = " ... [truncated]";
      result.storage =
          std::string(kShortSuffix.substr(0, std::min(kShortSuffix.size(), maxMessageBytes)));
      return result;
    }

    const std::size_t bodyBytes = utf8PrefixBoundary(msg, maxMessageBytes - suffix.size());
    result.storage.reserve(bodyBytes + suffix.size());
    result.storage.append(msg.substr(0, bodyBytes));
    result.storage.append(suffix);
    return result;
  }

  std::size_t formattedPrefixLength(int length, std::size_t bufferSize) {
    if (length <= 0 || bufferSize == 0) {
      return 0;
    }
    return std::min(static_cast<std::size_t>(length), bufferSize - 1);
  }

  std::string
  consolePrefix(const std::tm& tm, const std::timespec& ts, LogLevel level, const char* section) {
    char buffer[112];
    const int length = std::snprintf(
        buffer,
        sizeof(buffer),
        "%02d:%02d:%02d.%03ld [%d] [%s]",
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec,
        ts.tv_nsec / 1'000'000,
        static_cast<int>(::getpid()),
        levelTagAnsi(level)
    );

    std::string prefix(buffer, formattedPrefixLength(length, sizeof(buffer)));
    if (section != nullptr && section[0] != '\0') {
      prefix += " [\033[34m";
      prefix += section;
      prefix += "\033[0m]";
    }
    prefix += ' ';
    return prefix;
  }

  std::string
  filePrefix(const std::tm& tm, const std::timespec& ts, LogLevel level, const char* section) {
    char buffer[144];
    const int length = std::snprintf(
        buffer,
        sizeof(buffer),
        "%04d-%02d-%02d %02d:%02d:%02d.%03ld [%d] [%s]",
        tm.tm_year + 1900,
        tm.tm_mon + 1,
        tm.tm_mday,
        tm.tm_hour,
        tm.tm_min,
        tm.tm_sec,
        ts.tv_nsec / 1'000'000,
        static_cast<int>(::getpid()),
        levelTagPlain(level)
    );

    std::string prefix(buffer, formattedPrefixLength(length, sizeof(buffer)));
    if (section != nullptr && section[0] != '\0') {
      prefix += " [";
      prefix += section;
      prefix += ']';
    }
    prefix += ' ';
    return prefix;
  }

  std::size_t writeLine(FILE* stream, std::string_view prefix, std::string_view msg) {
    if (stream == nullptr) {
      return 0;
    }

    std::size_t bytes = 0;
    if (!prefix.empty()) {
      bytes += std::fwrite(prefix.data(), 1, prefix.size(), stream);
    }
    if (!msg.empty()) {
      bytes += std::fwrite(msg.data(), 1, msg.size(), stream);
    }
    if (std::fputc('\n', stream) != EOF) {
      ++bytes;
    }
    return bytes;
  }

  void flushLogFileUnlocked() {
    if (gLogFile == nullptr) {
      return;
    }
    if (!gDailyBuffer.empty()) {
      (void)std::fwrite(gDailyBuffer.data(), 1, gDailyBuffer.size(), gLogFile);
      gDailyBuffer.clear();
    }
    std::fflush(gLogFile);
    gBufferedFileLogLines = 0;
    gLastFileFlushAt = std::chrono::steady_clock::now();
  }

  void flushLogFileAtExit() {
    std::scoped_lock lock(gLogMutex);
    const DailyLogLock dailyLock;
    if (gDailyDirectoryFd < 0 || dailyLock)
      flushLogFileUnlocked();
  }

  bool shouldFlushLogFile(LogLevel level) {
    if (level >= LogLevel::Warn) {
      return true;
    }

    ++gBufferedFileLogLines;
    const auto now = std::chrono::steady_clock::now();
    return gBufferedFileLogLines >= kBufferedFileLogFlushLines
        || now - gLastFileFlushAt >= kBufferedFileLogFlushInterval;
  }

  void closeLogFileUnlocked() {
    if (gLogFile == nullptr) {
      return;
    }

    flushLogFileUnlocked();
    gCrashLogFd.store(-1, std::memory_order_release);
    std::fclose(gLogFile);
    gLogFile = nullptr;
  }

  std::uintmax_t currentLogFileSizeUnlocked() {
    if (gLogPath.empty()) {
      return 0;
    }

    std::error_code ec;
    const auto size = std::filesystem::file_size(gLogPath, ec);
    return ec ? 0 : size;
  }

  void openLogFileUnlocked() {
    if (gLogPath.empty()) {
      return;
    }

    gLogFile = std::fopen(gLogPath.c_str(), "ae");
    gCrashLogFd.store(gLogFile != nullptr ? ::fileno(gLogFile) : -1, std::memory_order_release);
    gLogSizeBytes = gLogFile == nullptr ? 0 : currentLogFileSizeUnlocked();
    gBufferedFileLogLines = 0;
    gLastFileFlushAt = std::chrono::steady_clock::now();
  }

  void rotateLogFileUnlocked() {
    closeLogFileUnlocked();

    if (gLogPath.empty() || gBackupLogPath.empty()) {
      return;
    }

    std::error_code ec;
    std::filesystem::remove(gBackupLogPath, ec);
    ec.clear();
    std::filesystem::rename(gLogPath, gBackupLogPath, ec);
    openLogFileUnlocked();
  }

  void closeDestinationUnlocked() {
    {
      const DailyLogLock dailyLock;
      closeLogFileUnlocked();
    }
    if (gDailyDirectoryFd >= 0) {
      close(gDailyDirectoryFd);
      gDailyDirectoryFd = -1;
    }
    gLogPath.clear();
    gDailyDate = {};
  }

  void registerExitFlushUnlocked() {
    if (gLogFile != nullptr && !gRegisteredExitFlush)
      gRegisteredExitFlush = std::atexit(flushLogFileAtExit) == 0;
  }

  void initSizeLogUnlocked(const fs::path& logPath) {
    gLogPath = logPath.string();
    gBackupLogPath = gLogPath + ".1";
    if (currentLogFileSizeUnlocked() > kMaxLogBytes)
      rotateLogFileUnlocked();
    else
      openLogFileUnlocked();
    registerExitFlushUnlocked();
  }

  year_month_day localDate(const std::tm& tm) {
    return year(tm.tm_year + 1900)
        / month(static_cast<unsigned>(tm.tm_mon + 1))
        / day(static_cast<unsigned>(tm.tm_mday));
  }

  std::string dateString(year_month_day date) {
    return std::format(
        "{:04}-{:02}-{:02}",
        static_cast<int>(date.year()),
        static_cast<unsigned>(date.month()),
        static_cast<unsigned>(date.day())
    );
  }

  void removeExpiredLogsUnlocked(year_month_day today) {
    const auto cutoff = sys_days(today) - days(gRetentionDays - 1);
    std::error_code ec;
    for (fs::directory_iterator it(gDailyDirectory, ec), end; !ec && it != end; it.increment(ec)) {
      const auto name = it->path().filename().string();
      if (!name.starts_with(gDailyPrefix)
          || !name.ends_with(".log")
          || name.size() != gDailyPrefix.size() + 14)
        continue;
      const auto date = std::string_view(name).substr(gDailyPrefix.size(), 10);
      int yearValue = 0;
      unsigned monthValue = 0;
      unsigned dayValue = 0;
      const auto parsePart = [](std::string_view part, auto& value) {
        const auto [parsedEnd, error] =
            std::from_chars(part.data(), part.data() + part.size(), value);
        return error == std::errc{} && parsedEnd == part.data() + part.size();
      };
      if (date[4] != '-'
          || date[7] != '-'
          || !parsePart(date.substr(0, 4), yearValue)
          || !parsePart(date.substr(5, 2), monthValue)
          || !parsePart(date.substr(8, 2), dayValue))
        continue;
      const auto candidate = year(yearValue) / month(monthValue) / day(dayValue);
      if (!candidate.ok() || dateString(candidate) != date || sys_days(candidate) >= cutoff)
        continue;
      std::error_code entryError;
      if (it->symlink_status(entryError).type() == fs::file_type::regular)
        (void)fs::remove(it->path(), entryError);
    }
  }

  void openDailyLogUnlocked(year_month_day today) {
    if (gLogFile != nullptr && gDailyDate == today)
      return;
    closeLogFileUnlocked();
    if (gDailyDate != today)
      removeExpiredLogsUnlocked(today);
    gDailyDate = today;
    const auto name = gDailyPrefix + dateString(today) + ".log";
    gLogPath = (gDailyDirectory / name).string();
    const int fd = openat(
        gDailyDirectoryFd,
        name.c_str(),
        O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK,
        0600
    );
    if (fd < 0)
      return;
    struct stat status{};
    if (fstat(fd, &status) == 0 && S_ISREG(status.st_mode))
      gLogFile = fdopen(fd, "a");
    if (gLogFile == nullptr) {
      close(fd);
      return;
    }
    gCrashLogFd.store(fd, std::memory_order_release);
    gBufferedFileLogLines = 0;
    gLastFileFlushAt = steady_clock::now();
    registerExitFlushUnlocked();
  }

  const char* fatalSignalMessage(int sig) noexcept {
    switch (sig) {
    case SIGSEGV:
      return "\n[ERR] [crash] Fatal signal SIGSEGV (11) received; terminating\n";
    case SIGABRT:
      return "\n[ERR] [crash] Fatal signal SIGABRT (6) received; terminating\n";
    case SIGBUS:
      return "\n[ERR] [crash] Fatal signal SIGBUS (7) received; terminating\n";
    case SIGFPE:
      return "\n[ERR] [crash] Fatal signal SIGFPE (8) received; terminating\n";
    case SIGILL:
      return "\n[ERR] [crash] Fatal signal SIGILL (4) received; terminating\n";
    default:
      return "\n[ERR] [crash] Fatal signal received; terminating\n";
    }
  }

  void writeAllAsyncSafe(int fd, const char* data, std::size_t size) noexcept {
    std::size_t written = 0;
    while (written < size) {
      const ssize_t rc = ::write(fd, data + written, size - written);
      if (rc > 0) {
        written += static_cast<std::size_t>(rc);
      } else if (rc < 0 && errno == EINTR) {
        continue;
      } else {
        break;
      }
    }
  }

  void fatalSignalHandler(int sig) noexcept {
    const char* msg = fatalSignalMessage(sig);
    const std::size_t len = std::char_traits<char>::length(msg);
    writeAllAsyncSafe(STDERR_FILENO, msg, len);
    const int crashFd = gCrashLogFd.load(std::memory_order_acquire);
    if (crashFd >= 0) {
      writeAllAsyncSafe(crashFd, msg, len);
    }
    void* frames[64]{};
    const int frameCount = ::backtrace(frames, 64);
    if (frameCount > 0) {
      constexpr const char kBacktraceHeader[] = "[ERR] [crash] Backtrace:\n";
      constexpr std::size_t kHeaderLen = sizeof(kBacktraceHeader) - 1;
      writeAllAsyncSafe(STDERR_FILENO, kBacktraceHeader, kHeaderLen);
      ::backtrace_symbols_fd(frames, frameCount, STDERR_FILENO);
      if (crashFd >= 0) {
        writeAllAsyncSafe(crashFd, kBacktraceHeader, kHeaderLen);
        ::backtrace_symbols_fd(frames, frameCount, crashFd);
      }
    }
    (void)::raise(sig);
  }

  void terminateHandler() noexcept {
    static std::atomic_flag inTerminate = ATOMIC_FLAG_INIT;
    if (inTerminate.test_and_set()) {
      std::abort();
    }
    try {
      if (const auto ex = std::current_exception()) {
        std::rethrow_exception(ex);
      }
      Logger("crash").error("std::terminate called without an active exception");
    } catch (const std::exception& error) {
      Logger("crash").error("Unhandled exception causing termination: {}", error.what());
    } catch (...) {
      Logger("crash").error("Unhandled non-standard exception causing termination");
    }
    flushLogFile();
    std::abort();
  }

  LogLevel mapGlibLogLevel(GLogLevelFlags level) noexcept {
    if ((level & (G_LOG_LEVEL_ERROR | G_LOG_LEVEL_CRITICAL)) != 0) {
      return LogLevel::Error;
    }
    if ((level & G_LOG_LEVEL_WARNING) != 0) {
      return LogLevel::Warn;
    }
    if ((level & (G_LOG_LEVEL_MESSAGE | G_LOG_LEVEL_INFO)) != 0) {
      return LogLevel::Info;
    }
    return LogLevel::Debug;
  }

  GLogWriterOutput
  glibLogWriter(GLogLevelFlags logLevel, const GLogField* fields, gsize nFields, gpointer) {
    const char* domain = nullptr;
    const char* message = nullptr;
    for (gsize i = 0; i < nFields; ++i) {
      if (fields[i].key == nullptr || fields[i].value == nullptr) {
        continue;
      }
      const std::string_view key(fields[i].key);
      if (key == "GLIB_DOMAIN" && fields[i].length < 0) {
        domain = static_cast<const char*>(fields[i].value);
      } else if (key == "MESSAGE" && fields[i].length < 0) {
        message = static_cast<const char*>(fields[i].value);
      }
    }
    std::string formatted;
    if (message == nullptr) {
      if (gchar* text = g_log_writer_format_fields(logLevel, fields, nFields, FALSE);
          text != nullptr) {
        formatted = text;
        g_free(text);
        message = formatted.c_str();
      }
    }
    if (message != nullptr && message[0] != '\0') {
      const char* section = (domain != nullptr && domain[0] != '\0') ? domain : "glib";
      detail::logMessage(mapGlibLogLevel(logLevel), section, message);
    }
    return G_LOG_WRITER_HANDLED;
  }

  void glibDefaultLogHandler(
      const gchar* logDomain,
      GLogLevelFlags logLevel,
      const gchar* message,
      gpointer
  ) {
    if (message == nullptr || message[0] == '\0') {
      return;
    }
    const char* section = (logDomain != nullptr && logDomain[0] != '\0') ? logDomain : "glib";
    detail::logMessage(mapGlibLogLevel(logLevel), section, message);
  }

} // namespace

std::string_view logLevelName(LogLevel level) {
  switch (level) {
  case LogLevel::Debug:
    return "debug";
  case LogLevel::Info:
    return "info";
  case LogLevel::Warn:
    return "warn";
  case LogLevel::Error:
    return "error";
  }
  return "unknown";
}

std::optional<LogLevel> parseLogLevel(std::string_view value) {
  if (value == "debug") {
    return LogLevel::Debug;
  }
  if (value == "info") {
    return LogLevel::Info;
  }
  if (value == "warn") {
    return LogLevel::Warn;
  }
  if (value == "error") {
    return LogLevel::Error;
  }
  return std::nullopt;
}

void initLogFile() {
  const char* cacheHome = std::getenv("XDG_CACHE_HOME");
  const char* home = std::getenv("HOME");

  std::string dir;
  if (cacheHome != nullptr && cacheHome[0] != '\0') {
    dir = std::string(cacheHome) + "/nythera";
  } else if (home != nullptr && home[0] != '\0') {
    dir = std::string(home) + "/.cache/nythera";
  } else {
    return; // no writable location available
  }

  std::error_code ec;
  std::filesystem::create_directories(dir, ec);
  if (ec) {
    return;
  }

  std::scoped_lock lock(gLogMutex);
  closeDestinationUnlocked();
  initSizeLogUnlocked(fs::path(dir) / "nythera.log");
}

void initLogFile(LogFileOptions options) { initLogFile(options, {}); }

void initLogFile(LogFileOptions options, fs::path directory) {
  const auto validComponent = [](std::string_view value) {
    return !value.empty()
        && value != "."
        && value != ".."
        && !value.contains('/')
        && !value.contains('\0');
  };
  if (!validComponent(options.application) || !validComponent(options.basename))
    return;
  if (directory.empty()) {
    const std::string state = FileUtils::stateDir(true);
    if (state.empty())
      return;
    directory = fs::path(state) / options.application / "logs";
  }
  std::error_code ec;
  fs::create_directories(directory, ec);
  if (ec)
    return;
  std::scoped_lock lock(gLogMutex);
  closeDestinationUnlocked();
  if (options.dailyRetentionDays == 0) {
    initSizeLogUnlocked(directory / (std::string(options.basename) + ".log"));
    return;
  }
  gDailyDirectoryFd = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  gDailyDirectory = std::move(directory);
  gDailyPrefix = std::string(options.basename) + '-';
  gRetentionDays = options.dailyRetentionDays;
  const DailyLogLock dailyLock;
  if (!dailyLock)
    return;
  const auto now = std::time(nullptr);
  std::tm tm{};
  localtime_r(&now, &tm);
  openDailyLogUnlocked(localDate(tm));
}

void setDiskLogLevel(LogLevel level) {
  std::scoped_lock lock(gLogMutex);
  gDiskMinLevel = level;
}

std::filesystem::path currentLogFilePath() {
  std::scoped_lock lock(gLogMutex);
  const DailyLogLock dailyLock;
  if (gLogFile == nullptr || (gDailyDirectoryFd >= 0 && !dailyLock))
    return {};
  flushLogFileUnlocked();
  return gLogPath;
}

void flushLogFile() {
  std::scoped_lock lock(gLogMutex);
  const DailyLogLock dailyLock;
  if (gDailyDirectoryFd >= 0 && !dailyLock)
    return;
  flushLogFileUnlocked();
}

void installCrashDiagnostics() {
  static std::once_flag once;
  std::call_once(once, [] {
    // Warm up libgcc_s unwinder outside signal context so ::backtrace() is safe in the handler.
    void* warmup[1]{};
    (void)::backtrace(warmup, 1);
    std::set_terminate(terminateHandler);
    struct sigaction action{};
    action.sa_handler = fatalSignalHandler;
    sigemptyset(&action.sa_mask);
    // glibc spells this high-bit mask as unsigned, but sa_flags is int.
    action.sa_flags = static_cast<int>(SA_RESETHAND);
    for (const int sig : {SIGSEGV, SIGABRT, SIGBUS, SIGFPE, SIGILL}) {
      (void)::sigaction(sig, &action, nullptr);
    }
  });
}

void installGlibLogHandler() {
  static std::once_flag once;
  std::call_once(once, [] {
    g_log_set_default_handler(glibDefaultLogHandler, nullptr);
    g_log_set_writer_func(glibLogWriter, nullptr, nullptr);
  });
}

namespace detail {

  void logMessage(LogLevel level, const char* section, std::string_view msg) {
    std::scoped_lock lock(gLogMutex);
    std::timespec ts{};
    std::timespec_get(&ts, TIME_UTC);
    std::tm tm{};
    localtime_r(&ts.tv_sec, &tm);

    // Console: respects gMinLevel, ANSI colours, time only
    if (level >= gMinLevel) {
      const std::string prefix = consolePrefix(tm, ts, level, section);
      const CappedLogMessage capped = capMessageForLine(msg, prefix.size());
      (void)writeLine(stderr, prefix, capped.text());
    }

    if (level < gDiskMinLevel)
      return;

    if (gDailyDirectoryFd >= 0) {
      const auto today = localDate(tm);
      std::optional<DailyLogLock> dailyLock;
      if (gLogFile == nullptr || gDailyDate != today) {
        dailyLock.emplace();
        if (!*dailyLock)
          return;
        openDailyLogUnlocked(today);
      }
      if (gLogFile != nullptr) {
        const std::string prefix = filePrefix(tm, ts, level, section);
        const CappedLogMessage capped = capMessageForLine(msg, prefix.size());
        const std::string_view cappedText = capped.text();
        // A stdio buffer can hold the tail of a line after a write. Assemble
        // complete records so no other process can append between their parts.
        gDailyBuffer.append(prefix);
        gDailyBuffer.append(cappedText);
        gDailyBuffer.push_back('\n');
        if (shouldFlushLogFile(level)) {
          if (!dailyLock) {
            dailyLock.emplace();
          }
          if (*dailyLock) {
            flushLogFileUnlocked();
          }
        }
      }
    } else if (gLogFile != nullptr) {
      const std::string prefix = filePrefix(tm, ts, level, section);
      const CappedLogMessage capped = capMessageForLine(msg, prefix.size());
      const std::string_view cappedText = capped.text();
      const std::uintmax_t lineBytes = prefix.size() + cappedText.size() + 1;
      if (gLogSizeBytes > 0 && gLogSizeBytes + lineBytes > kMaxLogBytes)
        rotateLogFileUnlocked();
      gLogSizeBytes += writeLine(gLogFile, prefix, cappedText);
      if (shouldFlushLogFile(level))
        flushLogFileUnlocked();
    }
  }

} // namespace detail

LogLevel currentLogLevel() {
  std::scoped_lock lock(gLogMutex);
  return gMinLevel;
}

void setLogLevel(LogLevel level) {
  std::scoped_lock lock(gLogMutex);
  gMinLevel = level;
}

void initLogLevelFromEnvironment() {
  const char* value = std::getenv(kLogLevelEnv);
  if (value == nullptr) {
    return;
  }

  const auto level = parseLogLevel(value);
  if (!level.has_value()) {
    logWarn("invalid {} '{}'; expected debug, info, warn, or error", kLogLevelEnv, value);
    return;
  }

  setLogLevel(*level);
  logInfo("log level set to {}", logLevelName(*level));
}
