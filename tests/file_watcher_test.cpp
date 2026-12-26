#include "core/files/file_watcher.h"
#include "test_isolation.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string_view>

namespace {

  void writeFile(const std::filesystem::path& path, std::string_view content) {
    std::ofstream out(path, std::ios::trunc);
    out << content;
  }

  void waitReadable(int fd, int timeoutMs = 1000) {
    pollfd pfd{.fd = fd, .events = POLLIN, .revents = 0};
    TEST_CHECK(::poll(&pfd, 1, timeoutMs) > 0);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-file-watcher"});
    const auto fileA = env.root() / "a.txt";
    const auto fileB = env.root() / "b.txt";
    writeFile(fileA, "init");
    writeFile(fileB, "init");

    FileWatcher watcher;
    TEST_CHECK(watcher.fd() >= 0);

    // 1. Consecutive writes across separate dispatches (< 100 ms apart) must both fire.
    int countA = 0;
    const auto idA = watcher.watch(fileA, [&countA] { ++countA; });
    writeFile(fileA, "one");
    waitReadable(watcher.fd());
    watcher.dispatch();
    TEST_CHECK(countA == 1);

    writeFile(fileA, "two");
    waitReadable(watcher.fd());
    watcher.dispatch();
    TEST_CHECK(countA == 2);

    // 2. Multiple writes before a single dispatch coalesce into one callback.
    writeFile(fileA, "three");
    writeFile(fileA, "four");
    writeFile(fileA, "five");
    waitReadable(watcher.fd());
    watcher.dispatch();
    TEST_CHECK(countA == 3);
    watcher.unwatch(idA);

    // 3. Removing another watch from inside a callback prevents it from firing in the same
    // dispatch.
    int firedA = 0;
    int firedB = 0;
    FileWatcher::WatchId watchA = 0;
    FileWatcher::WatchId watchB = 0;
    watchA = watcher.watch(fileA, [&] {
      ++firedA;
      watcher.unwatch(watchB);
    });
    watchB = watcher.watch(fileB, [&] {
      ++firedB;
      watcher.unwatch(watchA);
    });

    writeFile(fileA, "x");
    writeFile(fileB, "y");
    waitReadable(watcher.fd());
    watcher.dispatch();
    TEST_CHECK(firedA + firedB == 1);
  });
}
