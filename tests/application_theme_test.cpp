#include "core/timer_manager.h"
#include "test_check.h"
#include "test_isolation.h"
#include "theme/application_theme.h"
#include "theme/application_theme_overrides.h"
#include "theme/fixed_palette_json.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <poll.h>
#include <string>
#include <thread>

namespace {
  namespace fs = std::filesystem;

  void writeFile(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::trunc);
    TEST_CHECK(out.is_open());
    out << content;
    out.close();
  }

  void atomicWriteFile(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    const fs::path tmp = path.string() + ".tmp";
    std::ofstream out(tmp, std::ios::trunc);
    TEST_CHECK(out.is_open());
    out << content;
    out.close();
    fs::rename(tmp, path);
  }

  bool pumpUntilReload(
      nythera::theme::SharedAppearance& appearance,
      const bool& flag,
      int timeoutMs = 1500
  ) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (!flag && std::chrono::steady_clock::now() < deadline) {
      pollfd pfd{.fd = appearance.watchFd(), .events = POLLIN, .revents = 0};
      const int rc = ::poll(&pfd, 1, 25);
      if (rc > 0 && (pfd.revents & POLLIN) != 0) {
        appearance.checkReload();
      }
      TimerManager::instance().tick();
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return flag;
  }

  void testParseOverrides() {
    using namespace nythera::theme;
    const auto parsed = toml::parse(R"(
[theme]
inherit_shell = false
mode = "light"
theme_file = "/tmp/my-theme.json"

[theme.colors]
primary = "#112233"
secondary = "not-a-color"
unknown_role = "#445566"
)");
    const auto overrides = readApplicationThemeOverrides(parsed);
    TEST_CHECK(!overrides.inheritShellTheme);
    TEST_CHECK(overrides.modeOverride == ThemeMode::Light);
    TEST_CHECK(overrides.themeFile == fs::path("/tmp/my-theme.json"));
    TEST_CHECK(overrides.colorOverrides.size() == 1);
    TEST_CHECK(overrides.colorOverrides.contains(ColorRole::Primary));
    TEST_CHECK(overrides.colorOverrides.at(ColorRole::Primary) == rgbHex(0x112233));

    const auto empty = readApplicationThemeOverrides(toml::table{});
    TEST_CHECK(empty.inheritShellTheme);
    TEST_CHECK(!empty.modeOverride.has_value());
    TEST_CHECK(empty.themeFile.empty());
    TEST_CHECK(empty.colorOverrides.empty());
  }

  void testSharedAppearanceLiveReload() {
    using namespace nythera::theme;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-app-theme-live"});
    const fs::path& configHome = env.config();
    const fs::path& stateHome = env.state();
    const fs::path sharedTheme = configHome / "nythera" / "shared" / "theme.toml";
    const fs::path shellConfig = configHome / "nythera" / "shell" / "config.toml";
    const fs::path shellState = stateHome / "nythera" / "shell" / "state.toml";
    const fs::path wallpaper = env.work() / "bg.png";

    writeFile(wallpaper, "fake");
    writeFile(
        sharedTheme,
        "[theme]\nsource = \"builtin\"\nbuiltin = \"nythera\"\nmode = \"dark\"\n"
    );
    writeFile(shellConfig, "[accessibility]\nhigh_contrast = false\n");
    writeFile(shellState, "[wallpaper]\nlast = \"" + wallpaper.string() + "\"\n");

    ApplicationTheme appTheme;
    appTheme.apply();
    TEST_CHECK(appTheme.appearance().hasLoadedConfig());
    TEST_CHECK(!appTheme.themeService().isLightMode());
    TEST_CHECK(appTheme.appearance().getPaletteWallpaperPath() == wallpaper.string());

    bool reloaded = false;
    appTheme.setShellReloadCallback([&](const toml::table&) { reloaded = true; });

    // Live atomic update to shared/theme.toml flips dark -> light
    atomicWriteFile(
        sharedTheme,
        "[theme]\nsource = \"builtin\"\nbuiltin = \"nythera\"\nmode = \"light\"\n"
    );
    TEST_CHECK(pumpUntilReload(appTheme.appearance(), reloaded));
    TEST_CHECK(appTheme.themeService().isLightMode());

    // Invalid TOML retains the previous valid light mode
    writeFile(sharedTheme, "[theme\nbroken toml");
    reloaded = false;
    // Wait briefly so debounce fires if triggered, and confirm state is unchanged
    pumpUntilReload(appTheme.appearance(), reloaded, 350);
    TEST_CHECK(!reloaded);
    TEST_CHECK(appTheme.themeService().isLightMode());
  }

  void testIndependentModesAndOverrides() {
    using namespace nythera::theme;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-app-theme-overrides"});
    const fs::path sharedTheme = env.config() / "nythera" / "shared" / "theme.toml";
    writeFile(
        sharedTheme,
        "[theme]\nsource = \"builtin\"\nbuiltin = \"nythera\"\nmode = \"light\"\n"
    );

    ApplicationTheme appTheme;
    appTheme.apply();
    TEST_CHECK(appTheme.themeService().isLightMode());

    // Disable inheritance without mode override -> defaults to dark
    ApplicationThemeOverrides overrides;
    overrides.inheritShellTheme = false;
    appTheme.setOverrides(overrides, /*animate=*/false);
    TEST_CHECK(!appTheme.themeService().isLightMode());

    // Independent light mode while inheritance is disabled
    overrides.modeOverride = ThemeMode::Light;
    appTheme.setOverrides(overrides, /*animate=*/false);
    TEST_CHECK(appTheme.themeService().isLightMode());

    // Independent dark mode
    overrides.modeOverride = ThemeMode::Dark;
    appTheme.setOverrides(overrides, /*animate=*/false);
    TEST_CHECK(!appTheme.themeService().isLightMode());

    // Independent auto mode schedules cleanly
    overrides.modeOverride = ThemeMode::Auto;
    appTheme.setOverrides(overrides, /*animate=*/false);
    TEST_CHECK(appTheme.overrides().modeOverride == ThemeMode::Auto);

    // Colour override + export round-trip + theme_file override
    const Color customPrimary = rgbHex(0x22AA88);
    overrides.modeOverride = ThemeMode::Dark;
    overrides.colorOverrides[ColorRole::Primary] = customPrimary;
    appTheme.setOverrides(overrides, /*animate=*/false);
    TEST_CHECK(colorForRole(ColorRole::Primary) == customPrimary);

    const fs::path exported = env.work() / "exported.json";
    std::string error;
    TEST_CHECK(appTheme.exportTheme(exported, error));
    TEST_CHECK(error.empty());

    // Re-import via themeFile without colour override
    ApplicationThemeOverrides fileOverrides;
    fileOverrides.inheritShellTheme = false;
    fileOverrides.themeFile = exported;
    appTheme.setOverrides(fileOverrides, /*animate=*/false);
    TEST_CHECK(colorForRole(ColorRole::Primary) == customPrimary);
  }

} // namespace

int main() {
  testParseOverrides();
  testSharedAppearanceLiveReload();
  testIndependentModesAndOverrides();
  return 0;
}
