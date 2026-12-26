#include "config/config_merge.h"
#include "test_isolation.h"

#include <filesystem>
#include <fstream>
#include <string_view>

namespace {

  void writeToml(const std::filesystem::path& path, std::string_view content) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::trunc);
    out << content;
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-config-merge-symlink"});
    const auto cfgDir = env.config() / "nythera" / "shell";
    const auto externalDir = env.root() / "dots";
    std::filesystem::create_directories(cfgDir);
    std::filesystem::create_directories(externalDir);

    // 1. Valid symlink loads cleanly with no error.
    const auto target = externalDir / "extra.toml";
    const auto link = cfgDir / "extra.toml";
    writeToml(target, "wallpaper = \"/ok.png\"\n");
    std::filesystem::create_symlink(target, link);

    auto okResult = nythera::config::mergeConfigWithIncludes(cfgDir.string());
    TEST_CHECK(okResult.firstError.empty());
    TEST_CHECK(okResult.merged["wallpaper"].value<std::string>() == "/ok.png");

    // 2. Symlink loop makes status() fail (status_known == false), recording firstError.
    std::filesystem::remove(target);
    std::filesystem::create_symlink(target.filename(), target);

    auto loopResult = nythera::config::mergeConfigWithIncludes(cfgDir.string());
    TEST_CHECK(!loopResult.firstError.empty());
    TEST_CHECK(loopResult.firstErrorOrigin.file == link.string());

    // 3. Dangling symlink has known not_found status and does not record an error.
    std::filesystem::remove(target);

    auto danglingResult = nythera::config::mergeConfigWithIncludes(cfgDir.string());
    TEST_CHECK(danglingResult.firstError.empty());
    TEST_CHECK(!danglingResult.merged.contains("wallpaper"));
  });
}
