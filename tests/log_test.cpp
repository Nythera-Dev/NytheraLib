#include "core/log_file.h"
#include "test_isolation.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <glib.h>
#include <iterator>
#include <print>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

namespace {

  constexpr std::size_t kMaxLogBytes = 1 * 1024 * 1024;
  constexpr std::size_t kMaxLogLineBytes = 8 * 1024;

  namespace fs = std::filesystem;
  using namespace std::chrono;
  using nythera::test::ScopedEnvVar;
  using nythera::test::ScopedTestEnv;

  constexpr LogFileOptions kFilesLog{
      .application = "files",
      .basename = "files",
      .dailyRetentionDays = 7
  };
  constexpr LogFileOptions kShellLog{.application = "shell", .basename = "nythera"};

  std::string readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }

  bool expect(bool condition, const char* message) {
    if (!condition) {
      std::println(stderr, "log_test: {}", message);
    }
    return condition;
  }

  bool parsesLogLevels() {
    bool ok = true;
    ok = expect(parseLogLevel("debug") == LogLevel::Debug, "debug log level did not parse") && ok;
    ok = expect(parseLogLevel("info") == LogLevel::Info, "info log level did not parse") && ok;
    ok = expect(parseLogLevel("warn") == LogLevel::Warn, "warn log level did not parse") && ok;
    ok = expect(parseLogLevel("error") == LogLevel::Error, "error log level did not parse") && ok;
    ok = expect(!parseLogLevel("WRN").has_value(), "non-canonical log level was accepted") && ok;
    ok = expect(logLevelName(LogLevel::Warn) == "warn", "warn log level name was wrong") && ok;
    return ok;
  }

  bool readsLogLevelEnvironment() {
    setLogLevel(LogLevel::Info);
    bool ok =
        expect(setenv("NYTHERA_LOG_LEVEL", "warn", 1) == 0, "failed to set NYTHERA_LOG_LEVEL");
    initLogLevelFromEnvironment();
    ok = expect(currentLogLevel() == LogLevel::Warn, "environment log level was not applied") && ok;

    setLogLevel(LogLevel::Error);
    ok = expect(
             setenv("NYTHERA_LOG_LEVEL", "WRN", 1) == 0,
             "failed to set invalid NYTHERA_LOG_LEVEL"
         )
        && ok;
    initLogLevelFromEnvironment();
    ok = expect(
             currentLogLevel() == LogLevel::Error,
             "invalid environment log level changed current level"
         )
        && ok;
    unsetenv("NYTHERA_LOG_LEVEL");
    return ok;
  }

  bool writesCappedLogLines() {
    const ScopedTestEnv env({.prefix = "nythera-log-cap"});
    const auto& cacheRoot = env.cache();

    initLogFile();
    logWarn("{}", std::string(10'000, 'x'));

    const auto logPath = cacheRoot / "nythera" / "nythera.log";
    std::error_code ec;
    const auto size = std::filesystem::file_size(logPath, ec);
    bool ok = expect(!ec, "failed to stat capped log file");
    ok = expect(size <= kMaxLogLineBytes, "capped log line exceeded 8 KiB") && ok;

    const std::string log = readFile(logPath);
    ok = expect(log.contains("truncated, original=10000 bytes"), "missing truncation marker") && ok;

    return ok;
  }

  bool rotatesWhileRunning() {
    const ScopedTestEnv env({.prefix = "nythera-log-rotate"});
    const auto logDir = env.state() / "nythera/shell/logs";
    std::filesystem::create_directories(logDir);

    const auto logPath = logDir / "nythera.log";
    const std::size_t initialSize = kMaxLogBytes - 8;
    {
      std::ofstream out(logPath, std::ios::binary);
      const std::string chunk(4096, 'a');
      std::size_t written = 0;
      while (written + chunk.size() <= initialSize) {
        out.write(chunk.data(), static_cast<std::streamsize>(chunk.size()));
        written += chunk.size();
      }
      const std::string tail(initialSize - written, 'a');
      out.write(tail.data(), static_cast<std::streamsize>(tail.size()));
    }

    initLogFile(kShellLog);
    logWarn("rotate-now");

    const auto backupPath = logDir / "nythera.log.1";
    std::error_code ec;
    const auto backupSize = std::filesystem::file_size(backupPath, ec);
    bool ok = expect(!ec, "missing rotated backup");
    ok = expect(backupSize == initialSize, "rotated backup size did not match original log") && ok;

    const std::string currentLog = readFile(logPath);
    ok = expect(currentLog.contains("rotate-now"), "new log did not receive post-rotation line")
        && ok;
    ok = expect(currentLog.size() <= kMaxLogLineBytes, "post-rotation log line exceeded 8 KiB")
        && ok;

    fs::resize_file(logPath, kMaxLogBytes + 1);
    initLogFile(kShellLog);
    ok = expect(
             fs::file_size(backupPath) == kMaxLogBytes + 1,
             "startup did not replace the size backup"
         )
        && ok;
    ok = expect(fs::file_size(logPath) == 0, "startup did not open an empty size log") && ok;
    return ok;
  }

  sys_days localDay() {
    const auto now = std::time(nullptr);
    std::tm tm{};
    localtime_r(&now, &tm);
    return year(tm.tm_year + 1900)
        / month(static_cast<unsigned>(tm.tm_mon + 1))
        / day(static_cast<unsigned>(tm.tm_mday));
  }

  fs::path datedLog(const fs::path& dir, sys_days date) {
    const year_month_day day(date);
    return dir
        / std::format(
               "files-{:04}-{:02}-{:02}.log",
               static_cast<int>(day.year()),
               static_cast<unsigned>(day.month()),
               static_cast<unsigned>(day.day())
        );
  }

  void dailyRotationAndPaths() {
    const ScopedTestEnv env({.prefix = "nythera-log-daily"});
    const auto resetTimeZone = nythera::test::makeScopeExit([] { tzset(); });
    const ScopedEnvVar tz("TZ", "UTC+24");
    tzset();
    const auto dir = env.state() / "nythera/files/logs";
    const auto today = localDay();
    const auto retained = datedLog(dir, today - days(6));
    const auto expired = datedLog(dir, today - days(7));
    fs::create_directories(dir);
    std::ofstream(retained) << "keep until rollover";
    std::ofstream(expired) << "delete on startup";
    std::ofstream(dir / "files-2020-02-31.log") << "invalid date";
    std::ofstream(dir / "other-2020-01-01.log") << "unrelated log";
    fs::create_symlink(retained, datedLog(dir, today - days(9)));

    initLogFile(kFilesLog);
    logInfo("before-rollover");
    const auto oldLog = currentLogFilePath();
    TEST_CHECK(oldLog == datedLog(dir, today));
    TEST_CHECK(fs::exists(retained) && !fs::exists(expired));
    TEST_CHECK(fs::is_symlink(datedLog(dir, today - days(9))));
    {
      const ScopedEnvVar later("TZ", "UTC-24");
      tzset();
      TEST_CHECK(localDay() > today);
      TEST_CHECK(currentLogFilePath() == oldLog);
      logInfo("after-rollover");
      const auto newLog = currentLogFilePath();
      TEST_CHECK(newLog == datedLog(dir, localDay()));
      TEST_CHECK(readFile(oldLog).contains("before-rollover"));
      TEST_CHECK(!readFile(oldLog).contains("after-rollover"));
      TEST_CHECK(readFile(newLog).contains("after-rollover"));
      TEST_CHECK(!fs::exists(retained));
      TEST_CHECK(fs::exists(dir / "files-2020-02-31.log"));
      TEST_CHECK(fs::exists(dir / "other-2020-01-01.log"));

      initLogFile(kShellLog);
      logWarn("shell-destination");
      TEST_CHECK(currentLogFilePath() == env.state() / "nythera/shell/logs/nythera.log");
      TEST_CHECK(!readFile(newLog).contains("shell-destination"));
      TEST_CHECK(!readFile(currentLogFilePath()).contains("after-rollover"));

      const ScopedEnvVar overrideState(
          "NYTHERA_STATE_HOME",
          (env.root() / "override-state").string()
      );
      initLogFile(kFilesLog);
      TEST_CHECK(
          currentLogFilePath()
          == datedLog(env.root() / "override-state/nythera/files/logs", localDay())
      );

      const ScopedEnvVar unsetOverride("NYTHERA_STATE_HOME", nullptr);
      const ScopedEnvVar relative("XDG_STATE_HOME", "invalid-relative-state");
      initLogFile(kFilesLog);
      TEST_CHECK(
          currentLogFilePath()
          == datedLog(env.home() / ".local/state/nythera/files/logs", localDay())
      );
      const ScopedEnvVar unset("XDG_STATE_HOME", nullptr);
      initLogFile(kShellLog);
      TEST_CHECK(
          currentLogFilePath() == env.home() / ".local/state/nythera/shell/logs/nythera.log"
      );
      const auto customDirectory = env.work() / "explicit-logs";
      initLogFile(kFilesLog, customDirectory);
      TEST_CHECK(currentLogFilePath() == datedLog(customDirectory, localDay()));
    }
  }

  void independentFilters() {
    const ScopedTestEnv env({.prefix = "nythera-log-filters"});
    initLogFile(kFilesLog);
    setLogLevel(LogLevel::Info);
    const auto consolePath = env.root() / "stderr.txt";
    const int console = open(consolePath.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC, 0600);
    TEST_CHECK(console >= 0);
    const int stderrCopy = dup(STDERR_FILENO);
    TEST_CHECK(stderrCopy >= 0);
    {
      const auto restore = nythera::test::makeScopeExit([&] {
        fflush(stderr);
        (void)dup2(stderrCopy, STDERR_FILENO);
        close(stderrCopy);
        close(console);
      });
      TEST_CHECK(dup2(console, STDERR_FILENO) >= 0);
      logDebug("disk-only");
      setDiskLogLevel(LogLevel::Warn);
      logInfo("console-only");
      logError("shared-error");
      setDiskLogLevel(LogLevel::Debug);
    }
    const auto disk = readFile(currentLogFilePath());
    const auto stderrText = readFile(consolePath);
    TEST_CHECK(disk.contains("disk-only") && !stderrText.contains("disk-only"));
    TEST_CHECK(!disk.contains("console-only") && stderrText.contains("console-only"));
    TEST_CHECK(disk.contains("shared-error") && stderrText.contains("shared-error"));
    TEST_CHECK(!disk.contains('\033') && stderrText.contains('\033'));
    const std::string pidTag = std::format("[{}]", static_cast<int>(::getpid()));
    TEST_CHECK(disk.contains(pidTag) && stderrText.contains(pidTag));
  }

  constexpr int kConcurrentLines = 128;
  constexpr std::size_t kMessageSize = 5'000;

  int dailyWriter(char marker) {
    initLogFile(kFilesLog);
    for (int i = 0; i < kConcurrentLines; ++i)
      logDebug("{}", std::string(kMessageSize, marker));
    return 0;
  }

  void concurrentDailyWrites() {
    const ScopedTestEnv env({.prefix = "nythera-log-concurrent"});
    const ScopedEnvVar tz("TZ", "UTC");
    tzset();
    const auto dir = env.state() / "nythera/files/logs";
    const auto before = localDay();
    std::array<pid_t, 2> children{};
    const auto wait = nythera::test::makeScopeExit([&] {
      for (const auto child : children)
        if (child > 0)
          (void)waitpid(child, nullptr, 0);
    });
    for (std::size_t i = 0; i < children.size(); ++i) {
      const char marker[] = {static_cast<char>('A' + i), '\0'};
      children[i] = fork();
      TEST_CHECK(children[i] >= 0);
      if (children[i] == 0) {
        execl("/proc/self/exe", "log_test", "--daily-writer", marker, nullptr);
        _exit(127);
      }
    }
    for (auto& child : children) {
      int status = 0;
      const auto finished = waitpid(child, &status, 0);
      TEST_CHECK(finished == child);
      child = 0;
      TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
    std::array<int, 2> counts{};
    std::uintmax_t bytes = 0;
    for (auto day = before, last = localDay(); day <= last; day += days(1)) {
      const auto path = datedLog(dir, day);
      if (!fs::exists(path))
        continue;
      bytes += fs::file_size(path);
      std::ifstream in(path);
      for (std::string line; std::getline(in, line);) {
        const auto body = line.find("[DBG] ");
        TEST_CHECK(body != std::string::npos);
        const auto message = std::string_view(line).substr(body + 6);
        TEST_CHECK(
            message == std::string(kMessageSize, 'A') || message == std::string(kMessageSize, 'B')
        );
        ++counts[message.front() == 'A' ? 0 : 1];
      }
    }
    TEST_CHECK(bytes > kMaxLogBytes);
    TEST_CHECK(counts[0] == kConcurrentLines && counts[1] == kConcurrentLines);
  }

  void bufferingAndFlushingPolicy() {
    const ScopedTestEnv env({.prefix = "nythera-log-flush"});
    initLogFile(kFilesLog);
    const auto path = currentLogFilePath();
    TEST_CHECK(!path.empty());

    // Info is buffered until Warn flushes immediately (including prior buffered messages).
    logInfo("buffered-info");
    TEST_CHECK(!readFile(path).contains("buffered-info"));
    logWarn("immediate-warn");
    const auto afterWarn = readFile(path);
    TEST_CHECK(afterWarn.contains("buffered-info") && afterWarn.contains("immediate-warn"));

    // Debug is buffered until 64 messages accumulate.
    for (int i = 0; i < 63; ++i)
      logDebug("batch-line-{}", i);
    TEST_CHECK(!readFile(path).contains("batch-line-0"));
    logDebug("batch-line-63");
    const auto afterBatch = readFile(path);
    TEST_CHECK(afterBatch.contains("batch-line-0") && afterBatch.contains("batch-line-63"));

    // Buffered message flushes when a new message arrives >= 500ms after the last flush.
    logInfo("timer-buffered");
    TEST_CHECK(!readFile(path).contains("timer-buffered"));
    std::this_thread::sleep_for(std::chrono::milliseconds(520));
    logInfo("timer-trigger");
    const auto afterTimer = readFile(path);
    TEST_CHECK(afterTimer.contains("timer-buffered") && afterTimer.contains("timer-trigger"));
  }

  void throwUnhandled() { throw std::runtime_error("boom-unhandled"); }

  [[noreturn]] void triggerTerminate() noexcept {
    throwUnhandled();
    std::abort();
  }

  int crashChild(std::string_view mode) {
    initLogFile(kFilesLog);
    installCrashDiagnostics();
    installGlibLogHandler();
    if (mode == "--child-glib") {
      g_warning("glib-warning-captured");
      return 0;
    }
    if (mode == "--child-terminate") {
      triggerTerminate();
    }
    if (mode == "--child-sigsegv") {
      (void)::raise(SIGSEGV);
      return 1;
    }
    return 2;
  }

  void crashAndGlibDiagnostics() {
    const ScopedTestEnv env({.prefix = "nythera-log-crash"});
    const ScopedEnvVar tz("TZ", "UTC");
    tzset();
    const auto dir = env.state() / "nythera/files/logs";
    const auto before = localDay();

    const auto runChild = [](const char* flag) {
      const pid_t pid = fork();
      TEST_CHECK(pid >= 0);
      if (pid == 0) {
        execl("/proc/self/exe", "log_test", flag, nullptr);
        _exit(127);
      }
      int status = 0;
      TEST_CHECK(waitpid(pid, &status, 0) == pid);
      return status;
    };

    const int glibStatus = runChild("--child-glib");
    TEST_CHECK(WIFEXITED(glibStatus) && WEXITSTATUS(glibStatus) == 0);

    const int termStatus = runChild("--child-terminate");
    TEST_CHECK(WIFSIGNALED(termStatus) && WTERMSIG(termStatus) == SIGABRT);

    const int segvStatus = runChild("--child-sigsegv");
    TEST_CHECK(WIFSIGNALED(segvStatus) && WTERMSIG(segvStatus) == SIGSEGV);

    std::string combined;
    for (auto day = before, last = localDay(); day <= last; day += days(1)) {
      const auto path = datedLog(dir, day);
      if (fs::exists(path))
        combined += readFile(path);
    }
    TEST_CHECK(combined.contains("glib-warning-captured"));
    TEST_CHECK(combined.contains("boom-unhandled"));
    TEST_CHECK(combined.contains("SIGABRT"));
    TEST_CHECK(combined.contains("SIGSEGV"));
    TEST_CHECK(combined.contains("[ERR] [crash] Backtrace:"));
    TEST_CHECK(combined.contains("0x"));
  }

} // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::string_view(argv[1]) == "--daily-writer")
    return dailyWriter(argv[2][0]);
  if (argc == 2 && std::string_view(argv[1]).starts_with("--child-"))
    return crashChild(argv[1]);
  setLogLevel(LogLevel::Error);

  bool ok = true;
  ok = parsesLogLevels() && ok;
  ok = readsLogLevelEnvironment() && ok;
  ok = writesCappedLogLines() && ok;
  ok = rotatesWhileRunning() && ok;
  return ok ? nythera::test::runTest([] {
    dailyRotationAndPaths();
    independentFilters();
    concurrentDailyWrites();
    bufferingAndFlushingPolicy();
    crashAndGlibDiagnostics();
  })
            : 1;
}
