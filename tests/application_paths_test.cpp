#include "config/application_paths.h"
#include "system/internal_app_metadata.h"
#include "test_isolation.h"

namespace {

  void checkPaths(const std::filesystem::path& config, const std::filesystem::path& state) {
    TEST_CHECK(FileUtils::configDir() == config);
    TEST_CHECK(FileUtils::stateDir() == state);
    TEST_CHECK(FileUtils::applicationConfigDir("shell") == config / "shell");
    TEST_CHECK(FileUtils::applicationConfigDir("files") == config / "files");
    TEST_CHECK(FileUtils::sharedThemeConfigPath() == config / "shared/theme.toml");
    TEST_CHECK(FileUtils::applicationStateDir("shell") == state / "shell");
    TEST_CHECK(FileUtils::applicationStateDir("files") == state / "files");
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    using nythera::test::ScopedEnvVar;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-application-paths"});
    TEST_CHECK(internal_apps::appDefinitionForWindowTitle("Preferences") == nullptr);
    ApplicationRuntimeIdentity identity;
    identity.internalWindows.push_back({"example.app", "Preferences", "Example", "example.svg"});
    setApplicationRuntimeIdentity(std::move(identity));
    const auto* window = internal_apps::appDefinitionForAppId("example.app");
    TEST_CHECK(window && window->displayName == "Example");
    TEST_CHECK(internal_apps::appDefinitionForWindowTitle("Preferences") == window);
    const ScopedEnvVar xdgConfig("XDG_CONFIG_HOME", (env.root() / "xdg-config").string());
    const ScopedEnvVar xdgState("XDG_STATE_HOME", (env.root() / "xdg-state").string());
    const ScopedEnvVar xdgCache("XDG_CACHE_HOME", (env.root() / "xdg-cache").string());
    const ScopedEnvVar xdgData("XDG_DATA_HOME", (env.root() / "xdg-data").string());
    const ScopedEnvVar cacheOverride(
        "NYTHERA_CACHE_HOME",
        (env.root() / "override-cache").string()
    );
    TEST_CHECK(
        FileUtils::applicationCacheDir("shell") == env.root() / "override-cache/nythera/shell"
    );
    TEST_CHECK(
        FileUtils::applicationCacheDir("files") == env.root() / "override-cache/nythera/files"
    );
    TEST_CHECK(FileUtils::sharedCacheDir() == env.root() / "override-cache/nythera/shared");
    TEST_CHECK(FileUtils::applicationDataDir("shell") == env.data() / "nythera/shell");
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
    TEST_CHECK(FileUtils::applicationDataDir("files") == env.home() / ".local/share/nythera/files");
    const ScopedEnvVar noXdgConfig("XDG_CONFIG_HOME", "");
    const ScopedEnvVar noXdgState("XDG_STATE_HOME", nullptr);
    checkPaths(env.home() / ".config/nythera", env.home() / ".local/state/nythera");

    const ScopedEnvVar noHome("HOME", nullptr);
    TEST_CHECK(FileUtils::applicationConfigDir("shell").empty());
    TEST_CHECK(FileUtils::applicationStateDir("files").empty());
    TEST_CHECK(FileUtils::sharedThemeConfigPath().empty());
    TEST_CHECK(FileUtils::applicationCacheDir("shell").empty());
    TEST_CHECK(FileUtils::sharedDataDir().empty());

    // requireAbsolute checks for cacheDir / applicationCacheDir / sharedCacheDir.
    TEST_CHECK(FileUtils::cacheDir(true).empty());
    TEST_CHECK(FileUtils::applicationCacheDir("shell", true).empty());
    TEST_CHECK(FileUtils::sharedCacheDir(true).empty());

    const ScopedEnvVar relHome("HOME", "relative/home");
    const ScopedEnvVar relXdgCache("XDG_CACHE_HOME", "relative/xdg");
    const ScopedEnvVar relNytheraCache("NYTHERA_CACHE_HOME", "relative/nythera");
    TEST_CHECK(FileUtils::cacheDir(true).empty());
    TEST_CHECK(FileUtils::applicationCacheDir("shell", true).empty());

    const ScopedEnvVar absHome("HOME", env.home().string());
    TEST_CHECK(FileUtils::cacheDir(true) == env.home() / ".cache/nythera");
    TEST_CHECK(
        FileUtils::applicationCacheDir("shell", true) == env.home() / ".cache/nythera/shell"
    );

    const ScopedEnvVar absXdgCache("XDG_CACHE_HOME", (env.root() / "abs-xdg-cache").string());
    TEST_CHECK(
        FileUtils::applicationCacheDir("shell", true) == env.root() / "abs-xdg-cache/nythera/shell"
    );

    const ScopedEnvVar absNytheraCache(
        "NYTHERA_CACHE_HOME",
        (env.root() / "abs-nythera-cache").string()
    );
    TEST_CHECK(
        FileUtils::applicationCacheDir("shell", true)
        == env.root() / "abs-nythera-cache/nythera/shell"
    );
    TEST_CHECK(FileUtils::sharedCacheDir(true) == env.root() / "abs-nythera-cache/nythera/shared");
  });
}
