// [theme].mode is the app-facing mode: it is what the resolved callback carries to templates,
// the GTK color scheme, and theme_mode_changed hooks. [theme].shell_mode pins the palette
// Nythera itself renders with, without moving the app-facing mode.

#include "config/config_service.h"
#include "core/deferred_call.h"
#include "core/log_file.h"
#include "core/timer_manager.h"
#include "net/http_client.h"
#include "tests/test_check.h"
#include "tests/test_isolation.h"
#include "theme/builtin_palettes.h"
#include "theme/custom_palettes.h"
#include "theme/fixed_palette.h"
#include "theme/palette.h"
#include "theme/theme_service.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <poll.h>
#include <string>
#include <string_view>
#include <thread>

namespace {

  struct Resolution {
    std::string appliedMode; // mode handed to the resolved callback
    std::string mode;        // ThemeService::resolvedMode()
    std::string shellMode;   // ThemeService::resolvedShellMode()
    bool shellLight = false; // ThemeService::isLightMode()
    nythera::theme::GeneratedPalette generated;
  };

  Resolution resolve(const std::filesystem::path& configPath, std::string_view themeToml) {
    std::filesystem::create_directories(configPath.parent_path());
    {
      std::ofstream out(configPath, std::ios::trunc);
      TEST_CHECK(out << themeToml);
    }

    ConfigService config;
    HttpClient http;
    nythera::theme::ThemeService theme(config, http);

    Resolution result;
    theme.setResolvedCallback(
        [&result](const nythera::theme::GeneratedPalette& generated, std::string_view mode) {
          result.appliedMode = std::string(mode);
          result.generated = generated;
        }
    );
    theme.apply();
    for (auto& call : DeferredCall::takePending()) {
      call();
    }

    result.mode = std::string(theme.resolvedMode());
    result.shellMode = std::string(theme.resolvedShellMode());
    result.shellLight = theme.isLightMode();
    return result;
  }

  void checkInheritanceLogging() {
    namespace fs = std::filesystem;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-inheritance-logging"});
    const auto shellConfig = env.config() / "nythera/shell/config.toml";
    const auto shellState = env.state() / "nythera/shell/state.toml";
    const auto wallpaper = env.work() / "inherited-wallpaper.png";
    const auto write = [](const auto& path, std::string_view text) {
      fs::create_directories(path.parent_path());
      std::ofstream stream(path);
      TEST_CHECK(stream << text);
    };
    const auto logContents = [] {
      flushLogFile();
      std::ifstream stream(currentLogFilePath());
      TEST_CHECK(stream.good());
      return std::string(std::istreambuf_iterator<char>(stream), {});
    };
    write(shellConfig, "[theme]\nshell_mode = 'light'\n[bar.fixture]\n");
    write(shellState, "[wallpaper]\ndefault = '" + wallpaper.string() + "'\n");

    initLogFile({.application = "files", .basename = "files", .dailyRetentionDays = 7});
    ConfigService inherited(ConfigService::SettingsAccess::InheritanceOnly);
    TEST_CHECK(inherited.config().theme.shellMode == ShellThemeMode::Light);
    TEST_CHECK(inherited.getPaletteWallpaperPath() == wallpaper.string());
    const auto inheritedLog = logContents();
    TEST_CHECK(inheritedLog.contains(
        "[shell-inheritance] Loaded Shell settings for appearance inheritance"
    ));
    TEST_CHECK(!inheritedLog.contains("[state] loading"));
    TEST_CHECK(!inheritedLog.contains("bar order:") && !inheritedLog.contains("bar(s) defined"));
    TEST_CHECK(
        !inheritedLog.contains("idle behaviors=")
        && !inheritedLog.contains("hooks kinds with commands=")
    );

    initLogFile({.application = "nythera-shell", .basename = "nythera"});
    ConfigService shell;
    const auto shellLog = logContents();
    for (const auto* summary :
         {"bar order: fixture", "idle behaviors=", "hooks kinds with commands="})
      TEST_CHECK(shellLog.contains(summary));
    TEST_CHECK(!shellLog.contains("[shell-inheritance]"));

    initLogFile({.application = "files", .basename = "files", .dailyRetentionDays = 7});
    write(shellState, "[wallpaper]\ndefault = [");
    write(shellConfig, "[theme]\nshell_mode = [");
    inherited.forceReload();
    TEST_CHECK(inherited.config().theme.shellMode == ShellThemeMode::Light);
    const auto invalidLog = logContents();
    TEST_CHECK(invalidLog.contains("[WRN] [state] parse error in " + shellState.string()));
    TEST_CHECK(invalidLog.contains("[WRN] [config] parse error in " + shellConfig.string()));
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    checkInheritanceLogging();
    {
      const nythera::test::ScopedTestEnv env({.prefix = "nythera-theme-shell-mode"});
      const std::filesystem::path configPath = env.config() / "nythera" / "shell" / "config.toml";

      // follow: one mode drives Nythera and apps together.
      {
        const Resolution r =
            resolve(configPath, "[theme]\nmode = \"light\"\nshell_mode = \"follow\"\n");
        TEST_CHECK(r.mode == "light");
        TEST_CHECK(r.shellMode == "light");
        TEST_CHECK(r.shellLight);
        TEST_CHECK(r.appliedMode == "light");
      }

      // Pinned dark shell, light apps: only the shell palette is held back.
      {
        const Resolution r =
            resolve(configPath, "[theme]\nmode = \"light\"\nshell_mode = \"dark\"\n");
        TEST_CHECK(r.mode == "light");
        TEST_CHECK(r.shellMode == "dark");
        TEST_CHECK(!r.shellLight);
        TEST_CHECK(r.appliedMode == "light");
      }

      // The inverse pinning, so a light shell cannot leak into what apps are told.
      {
        const Resolution r =
            resolve(configPath, "[theme]\nmode = \"dark\"\nshell_mode = \"light\"\n");
        TEST_CHECK(r.mode == "dark");
        TEST_CHECK(r.shellMode == "light");
        TEST_CHECK(r.shellLight);
        TEST_CHECK(r.appliedMode == "dark");
      }

      // An unset shell_mode behaves like follow.
      {
        const Resolution r = resolve(configPath, "[theme]\nmode = \"dark\"\n");
        TEST_CHECK(r.mode == "dark");
        TEST_CHECK(r.shellMode == "dark");
        TEST_CHECK(!r.shellLight);
        TEST_CHECK(r.appliedMode == "dark");
      }
    }

    // Legacy compatibility: when ~/.config/nythera/shell/ has no TOML files, read-only
    // legacy state/nythera/settings.toml still resolves theme mode without modifying disk.
    {
      const nythera::test::ScopedTestEnv env({.prefix = "nythera-theme-shell-mode-legacy"});
      const std::filesystem::path legacySettings = env.state() / "nythera" / "settings.toml";
      constexpr std::string_view legacyToml = "[theme]\nmode = \"light\"\nshell_mode = \"dark\"\n";
      const Resolution r = resolve(legacySettings, legacyToml);
      TEST_CHECK(r.mode == "light");
      TEST_CHECK(r.shellMode == "dark");
      TEST_CHECK(!r.shellLight);
      TEST_CHECK(r.appliedMode == "light");

      std::ifstream in(legacySettings);
      TEST_CHECK(std::string(std::istreambuf_iterator<char>(in), {}) == legacyToml);
    }

    // Shared ~/.config/nythera/shared/theme.toml + ~/.config/nythera/shared/palettes/, Shell
    // override precedence, and live inotify reload when theme.toml is created or updated
    // externally.
    {
      const nythera::test::ScopedTestEnv env({.prefix = "nythera-shared-theme"});
      const std::filesystem::path nytheraDir = env.config() / "nythera";
      const std::filesystem::path sharedThemePath = nytheraDir / "shared" / "theme.toml";
      const std::filesystem::path shellConfigPath = nytheraDir / "shell" / "config.toml";

      const Resolution sharedOnly =
          resolve(sharedThemePath, "[theme]\nmode = \"light\"\nshell_mode = \"dark\"\n");
      TEST_CHECK(!std::filesystem::exists(nytheraDir / "shell"));
      TEST_CHECK(sharedOnly.mode == "light");
      TEST_CHECK(sharedOnly.shellMode == "dark");
      TEST_CHECK(!sharedOnly.shellLight);

      const auto* ayu = nythera::theme::findBuiltinPalette("Ayu");
      const auto* nytheraDefault = nythera::theme::findBuiltinPalette("Nythera");
      TEST_CHECK(ayu != nullptr && nytheraDefault != nullptr);
      const nythera::theme::GeneratedPalette ayuGenerated =
          nythera::theme::expandBuiltinPalette(*ayu);
      TEST_CHECK(nythera::theme::saveCustomPaletteFromGenerated("shared-custom", ayuGenerated));
      TEST_CHECK(
          std::filesystem::exists(nytheraDir / "shared" / "palettes" / "shared-custom.json")
      );

      const Resolution customRes = resolve(
          sharedThemePath,
          "[theme]\nmode = \"dark\"\nsource = \"custom\"\ncustom_palette = "
          "\"shared-custom\"\nbuiltin = \"Nythera\"\n"
      );
      TEST_CHECK(customRes.generated.dark.at("primary") == ayuGenerated.dark.at("primary"));
      TEST_CHECK(
          customRes.generated.dark.at("primary")
          != nythera::theme::expandBuiltinPalette(*nytheraDefault).dark.at("primary")
      );

      // Shell config under ~/.config/nythera/shell/ overrides shared theme.toml while keeping other
      // keys.
      std::filesystem::create_directories(shellConfigPath.parent_path());
      {
        std::ofstream out(sharedThemePath, std::ios::trunc);
        TEST_CHECK(out << "[theme]\nmode = \"light\"\nshell_mode = \"dark\"\nbuiltin = \"Ayu\"\n");
      }
      {
        std::ofstream out(shellConfigPath, std::ios::trunc);
        TEST_CHECK(out << "[theme]\nshell_mode = \"light\"\n");
      }
      {
        ConfigService config;
        TEST_CHECK(config.config().theme.mode == ThemeMode::Light);
        TEST_CHECK(config.config().theme.shellMode == ShellThemeMode::Light);
        TEST_CHECK(config.config().theme.builtinPalette == "Ayu");
      }

      // Live reload from empty state when shared theme.toml is created externally.
      std::filesystem::remove_all(nytheraDir);
      ConfigService watched(ConfigService::SettingsAccess::InheritanceOnly);
      HttpClient http;
      nythera::theme::ThemeService theme(watched, http);
      std::string latestMode;
      theme.setResolvedCallback(
          [&latestMode](const nythera::theme::GeneratedPalette&, std::string_view mode) {
            latestMode = std::string(mode);
          }
      );
      theme.apply();
      for (auto& call : DeferredCall::takePending()) {
        call();
      }
      TEST_CHECK(latestMode == "dark");
      watched.addReloadCallback([&theme] { theme.onConfigReload(); }, "theme-test");

      std::filesystem::create_directories(sharedThemePath.parent_path());
      {
        std::ofstream out(sharedThemePath, std::ios::trunc);
        TEST_CHECK(out << "[theme]\nmode = \"light\"\nshell_mode = \"follow\"\n");
      }
      pollfd pfd{.fd = watched.watchFd(), .events = POLLIN, .revents = 0};
      TEST_CHECK(pfd.fd >= 0 && ::poll(&pfd, 1, 500) == 1 && (pfd.revents & POLLIN) != 0);
      watched.checkReload();
      std::this_thread::sleep_for(std::chrono::milliseconds(170));
      TimerManager::instance().tick();
      TEST_CHECK(watched.config().theme.mode == ThemeMode::Light);
      TEST_CHECK(theme.resolvedMode() == "light");
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
      TimerManager::instance().tick();
      for (auto& call : DeferredCall::takePending()) {
        call();
      }
      TEST_CHECK(latestMode == "light");
    }
  });
}
