#include "config/application_paths.h"
#include "test_isolation.h"

namespace {

  void checkPaths(const std::filesystem::path& config, const std::filesystem::path& state) {
    using FileUtils::Application;
    TEST_CHECK(FileUtils::configDir() == config);
    TEST_CHECK(FileUtils::stateDir() == state);
    TEST_CHECK(FileUtils::applicationConfigDir(Application::Shell) == config / "shell");
    TEST_CHECK(FileUtils::applicationConfigDir(Application::Files) == config / "files");
    TEST_CHECK(FileUtils::sharedThemeConfigPath() == config / "shared/theme.toml");
    TEST_CHECK(FileUtils::applicationStateDir(Application::Shell) == state / "shell");
    TEST_CHECK(FileUtils::applicationStateDir(Application::Files) == state / "files");
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    using nythera::test::ScopedEnvVar;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-application-paths"});
    const ScopedEnvVar xdgConfig("XDG_CONFIG_HOME", (env.root() / "xdg-config").string());
    const ScopedEnvVar xdgState("XDG_STATE_HOME", (env.root() / "xdg-state").string());
    const ScopedEnvVar xdgCache("XDG_CACHE_HOME", (env.root() / "xdg-cache").string());
    const ScopedEnvVar xdgData("XDG_DATA_HOME", (env.root() / "xdg-data").string());
    const ScopedEnvVar cacheOverride(
        "NYTHERA_CACHE_HOME",
        (env.root() / "override-cache").string()
    );
    using FileUtils::Application;
    TEST_CHECK(
        FileUtils::applicationCacheDir(Application::Shell)
        == env.root() / "override-cache/nythera/shell"
    );
    TEST_CHECK(
        FileUtils::applicationCacheDir(Application::Files)
        == env.root() / "override-cache/nythera/files"
    );
    TEST_CHECK(FileUtils::sharedCacheDir() == env.root() / "override-cache/nythera/shared");
    TEST_CHECK(FileUtils::applicationDataDir(Application::Shell) == env.data() / "nythera/shell");
    TEST_CHECK(FileUtils::sharedStateDir() == env.state() / "nythera/shared");
    TEST_CHECK(FileUtils::sharedConfigDir() == env.config() / "nythera/shared");
    checkPaths(env.config() / "nythera", env.state() / "nythera");

    const ScopedEnvVar configOverride("NYTHERA_CONFIG_HOME", nullptr);
    const ScopedEnvVar stateOverride("NYTHERA_STATE_HOME", "");
    checkPaths(env.root() / "xdg-config/nythera", env.root() / "xdg-state/nythera");

    const ScopedEnvVar noCacheOverride("NYTHERA_CACHE_HOME", "");
    const ScopedEnvVar noDataOverride("NYTHERA_DATA_HOME", nullptr);
    TEST_CHECK(FileUtils::cacheDir() == env.root() / "xdg-cache/nythera");
    TEST_CHECK(FileUtils::sharedDataDir() == env.root() / "xdg-data/nythera/shared");
    const ScopedEnvVar noXdgCache("XDG_CACHE_HOME", "");
    const ScopedEnvVar noXdgData("XDG_DATA_HOME", nullptr);
    TEST_CHECK(FileUtils::cacheDir() == env.home() / ".cache/nythera");
    TEST_CHECK(
        FileUtils::applicationDataDir(Application::Files)
        == env.home() / ".local/share/nythera/files"
    );
    const ScopedEnvVar noXdgConfig("XDG_CONFIG_HOME", "");
    const ScopedEnvVar noXdgState("XDG_STATE_HOME", nullptr);
    checkPaths(env.home() / ".config/nythera", env.home() / ".local/state/nythera");

    const ScopedEnvVar noHome("HOME", nullptr);
    TEST_CHECK(FileUtils::applicationConfigDir(FileUtils::Application::Shell).empty());
    TEST_CHECK(FileUtils::applicationStateDir(FileUtils::Application::Files).empty());
    TEST_CHECK(FileUtils::sharedThemeConfigPath().empty());
    TEST_CHECK(FileUtils::applicationCacheDir(Application::Shell).empty());
    TEST_CHECK(FileUtils::sharedDataDir().empty());
  });
}
