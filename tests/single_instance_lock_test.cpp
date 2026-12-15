#include "app/single_instance_lock.h"
#include "test_isolation.h"

#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <filesystem>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

  constexpr const char* kExecutable = "/proc/self/exe";

  void runChild(const char* mode, const char* fd = "", const char* path = "") {
    const pid_t child = ::fork();
    TEST_CHECK(child >= 0);
    if (child == 0) {
      ::execl(kExecutable, kExecutable, mode, fd, path, static_cast<char*>(nullptr));
      ::_exit(127);
    }

    int status = 0;
    pid_t waited;
    do {
      waited = ::waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    TEST_CHECK(waited == child);
    TEST_CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
  }

  bool isCloseOnExec(int fd) {
    const int flags = ::fcntl(fd, F_GETFD);
    TEST_CHECK(flags >= 0);
    return (flags & FD_CLOEXEC) != 0;
  }

  void checkUnrelatedExec(int fd, const char* lockPath) {
    struct stat lock{};
    TEST_CHECK(::stat(lockPath, &lock) == 0);
    struct stat inherited{};
    if (::fstat(fd, &inherited) == 0) {
      // The fd number can be reused, but it must no longer name the lock.
      TEST_CHECK(inherited.st_dev != lock.st_dev || inherited.st_ino != lock.st_ino);
    } else {
      TEST_CHECK(errno == EBADF);
    }
    SingleInstanceLock contender("test-lock");
    TEST_CHECK(!contender.tryAcquire());
  }

} // namespace

int main(int argc, char** argv) {
  return nythera::test::runTest([&] {
    if (argc == 1) {
      const nythera::test::ScopedTestEnv env({.prefix = "nythera-single-instance-lock"});
      const nythera::test::ScopedEnvVar display("WAYLAND_DISPLAY", "lock-test");
      {
        SingleInstanceLock shell("shell-test");
        SingleInstanceLock files("files-test");
        TEST_CHECK(shell.tryAcquire() && files.tryAcquire());
        TEST_CHECK(shell.path() != files.path());
      }
      runChild("restart");

      // The restart process and its child have exited. The next instance
      // uses the same existing lock file and can acquire and release it.
      {
        SingleInstanceLock next("test-lock");
        TEST_CHECK(next.tryAcquire() && next.held());
      }
      SingleInstanceLock next("test-lock");
      TEST_CHECK(next.tryAcquire() && next.held());
      return;
    }

    TEST_CHECK(argc == 4);
    const char* fixture = std::getenv("NYTHERA_TEST_FIXTURE_ROOT");
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    const char* display = std::getenv("WAYLAND_DISPLAY");
    TEST_CHECK(fixture != nullptr && runtime != nullptr && display != nullptr);
    TEST_CHECK(
        std::filesystem::path(fixture) / "runtime" == runtime
        && std::string_view(display) == "lock-test"
    );

    const std::string_view mode(argv[1]);
    if (mode == "blocked") {
      SingleInstanceLock contender("test-lock");
      TEST_CHECK(!contender.tryAcquire());
    } else if (mode == "restart") {
      SingleInstanceLock original("test-lock");
      TEST_CHECK(original.tryAcquire() && original.held());
      TEST_CHECK(isCloseOnExec(original.fd()));
      runChild("blocked");

      TEST_CHECK(original.prepareForExecRestart());
      const auto fd = std::to_string(original.fd());
      ::execl(kExecutable, kExecutable, "adopt", fd.c_str(), "", static_cast<char*>(nullptr));
      TEST_CHECK(false && "restart exec failed");
    } else if (mode == "adopt") {
      const int fd = std::stoi(argv[2]);
      TEST_CHECK(!isCloseOnExec(fd));
      SingleInstanceLock contender("test-lock");
      TEST_CHECK(!contender.tryAcquire());
      SingleInstanceLock replacement("test-lock");
      TEST_CHECK(replacement.adoptInherited(fd));
      TEST_CHECK(replacement.fd() == fd);
      runChild("unrelated", argv[2], replacement.path().c_str());
      TEST_CHECK(isCloseOnExec(fd));
    } else if (mode == "unrelated") {
      checkUnrelatedExec(std::stoi(argv[2]), argv[3]);
    } else {
      TEST_CHECK(false && "unknown test mode");
    }
  });
}
