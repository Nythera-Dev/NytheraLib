#include "test_check.h"
#include "test_isolation.h"
#include "theme/builtin_palettes.h"
#include "theme/community_palettes.h"
#include "theme/theme_service.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <utility>

namespace {
  struct Appearance final : AppearanceProvider {
    ThemeConfig config;
    LocationConfig location;
    AccessibilityConfig accessibility;
    ShadowConfig shadow;
    std::string wallpaper;

    const ThemeConfig& themeConfig() const override { return config; }
    const LocationConfig& locationConfig() const override { return location; }
    const AccessibilityConfig& accessibilityConfig() const override { return accessibility; }
    const ShadowConfig& shadowConfig() const override { return shadow; }
    std::string getPaletteWallpaperPath() const override { return wallpaper; }
  };

  void runChecks() {
    using namespace nythera::theme;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-theme-service"});
    Appearance appearance;
    appearance.wallpaper = (env.work() / "wallpaper").string();
    TEST_CHECK(std::ofstream(appearance.wallpaper) << "fixture");
    GeneratedPalette result;
    const auto capture = [&](const GeneratedPalette& value, std::string_view) { result = value; };

    // A local-only application still resolves a complete fallback for both optional sources.
    ThemeService local(appearance);
    local.setResolvedCallback(capture);
    local.apply();
    const auto builtin = result;
    TEST_CHECK(builtin.dark.contains("primary") && builtin.light.contains("primary"));
    appearance.config.communityPalette = "uncached";
    for (auto source : {PaletteSource::Community, PaletteSource::Wallpaper}) {
      appearance.config.source = source;
      result = {};
      local.apply();
      TEST_CHECK(result == builtin);
    }

    int decodes = 0;
    std::function<void(bool)> complete;
    {
      ThemeService integrated(
          appearance,
          [&](std::string_view url,
              const std::filesystem::path& path,
              std::function<void(bool)> done) {
            TEST_CHECK(url == communityPaletteDownloadUrl("uncached"));
            TEST_CHECK(path == communityPaletteCachePath("uncached"));
            TEST_CHECK(!complete);
            complete = std::move(done);
          },
          [&](const std::string& path, Scheme scheme) -> std::optional<GeneratedPalette> {
            TEST_CHECK(path == appearance.wallpaper && scheme == Scheme::Content);
            ++decodes;
            return expandBuiltinPalette(*findBuiltinPalette("Ayu"));
          }
      );
      integrated.setResolvedCallback(capture);
      integrated.apply();
      integrated.apply();
      TEST_CHECK(decodes == 1 && result.dark.at("primary") != builtin.dark.at("primary"));
      appearance.config.source = PaletteSource::Community;
      integrated.apply();
      integrated.apply();
      TEST_CHECK(complete && result == builtin);
    }
    // The client may finish a pending download after the appearance service is gone.
    complete(true);
  }
} // namespace

int main() { return nythera::test::runTest(runChecks); }
