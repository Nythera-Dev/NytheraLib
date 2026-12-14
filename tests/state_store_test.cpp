#include "config/atomic_file.h"
#include "config/state_store.h"
#include "test_isolation.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <print>
#include <string>
#include <string_view>
#include <utility>

namespace {
  bool expect(bool condition, const char* message) {
    if (!condition) {
      std::println(stderr, "state_store_test: {}", message);
    }
    return condition;
  }

  std::filesystem::path uniqueTestDir() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    return std::filesystem::temp_directory_path()
        / ("nythera-state-store-test-" + std::to_string(now));
  }

  constexpr std::filesystem::perms fileModeMask() {
    using P = std::filesystem::perms;
    return P::owner_read
        | P::owner_write
        | P::owner_exec
        | P::group_read
        | P::group_write
        | P::group_exec
        | P::others_read
        | P::others_write
        | P::others_exec;
  }

  constexpr std::filesystem::perms ownerOnlyMode() {
    return std::filesystem::perms::owner_read | std::filesystem::perms::owner_write;
  }

  std::filesystem::perms fileMode(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::status(path, ec).permissions() & fileModeMask();
  }

  std::string readText(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::string out;
    char buffer[256]{};
    while (in.read(buffer, sizeof(buffer)) || in.gcount() > 0) {
      out.append(buffer, static_cast<std::size_t>(in.gcount()));
    }
    return out;
  }

  bool boolStateRoundTrips() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    std::filesystem::remove_all(dir);

    StateStore store(path);
    store.load();

    bool ok = true;
    ok = expect(
             !store.boolValue("wallpaper_panel", "flatten").has_value(),
             "missing bool should be empty"
         )
        && ok;
    ok = expect(store.setBool("wallpaper_panel", "flatten", true), "failed to write bool") && ok;

    const std::string content = readText(path);
    ok = expect(content.contains("[wallpaper_panel]"), "owner table was not written") && ok;
    ok = expect(content.contains("flatten = true"), "bool value was not written") && ok;

    StateStore loaded(path);
    loaded.load();
    ok = expect(
             loaded.boolValue("wallpaper_panel", "flatten").value_or(false),
             "bool did not reload"
         )
        && ok;
    ok = expect(loaded.setBool("wallpaper_panel", "flatten", false), "failed to update bool") && ok;

    StateStore reloaded(path);
    reloaded.load();
    ok = expect(
             !reloaded.boolValue("wallpaper_panel", "flatten").value_or(true),
             "updated bool did not reload"
         )
        && ok;
    ok = expect(!reloaded.setBool("wallpaper.panel", "flatten", true), "invalid owner was accepted")
        && ok;
    ok = expect(reloaded.clearOwner("wallpaper_panel"), "failed to clear owner table") && ok;
    ok = expect(
             !reloaded.boolValue("wallpaper_panel", "flatten").has_value(),
             "cleared owner remained visible"
         )
        && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  void stringArraysRoundTripAndRejectInvalidState() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    const std::vector<std::string> keys = {
        "official:CaseAuthor/Plugin",
        "community:CaseAuthor/Plugin"
    };
    StateStore store(path);
    TEST_CHECK(!store.stringArrayValue("plugin_store", "recommended_plugin_keys").has_value());
    TEST_CHECK(store.setStringArray("plugin_store", "recommended_plugin_keys", keys));
    TEST_CHECK(fileMode(path) == ownerOnlyMode());
    StateStore loaded(path);
    loaded.load();
    TEST_CHECK(loaded.stringArrayValue("plugin_store", "recommended_plugin_keys") == keys);
    TEST_CHECK(loaded.setStringArray("plugin_store", "recommended_plugin_keys", {}));
    loaded.load();
    TEST_CHECK(
        loaded.stringArrayValue("plugin_store", "recommended_plugin_keys")
        == std::vector<std::string>{}
    );
    {
      std::ofstream out(path, std::ios::trunc);
      out << "[plugin_store]\nrecommended_plugin_keys = [\"official:CaseAuthor/Plugin\", 1]\n";
    }
    loaded.load();
    TEST_CHECK(loaded.contains("plugin_store", "recommended_plugin_keys"));
    TEST_CHECK(!loaded.stringArrayValue("plugin_store", "recommended_plugin_keys").has_value());
    {
      std::ofstream out(path, std::ios::trunc);
      out << "plugin_store = 7\n";
    }
    loaded.load();
    TEST_CHECK(!loaded.ownerValid("plugin_store"));

    TEST_CHECK(store.setString("plugin_store", "recommendation_secret", "persisted"));
    // A directory at the atomic target forces an IO failure without changing permissions or user
    // state.
    std::filesystem::remove(path);
    std::filesystem::create_directory(path);
    TEST_CHECK(!store.setString("plugin_store", "recommendation_secret", "unsaved"));
    TEST_CHECK(store.stringValue("plugin_store", "recommendation_secret") == "persisted");
    TEST_CHECK(!store.setStringArray("plugin_store", "recommended_plugin_keys", {}));
    TEST_CHECK(store.stringArrayValue("plugin_store", "recommended_plugin_keys") == keys);
    std::filesystem::remove_all(dir);
  }

  bool stateFileIsOwnerOnlyOnCreate() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    std::filesystem::remove_all(dir);

    StateStore store(path);
    store.load();

    bool ok = true;
    ok = expect(
             store.setString("calendar_credentials", "personal_password", "secret"),
             "failed to write string"
         )
        && ok;
    ok = expect(fileMode(path) == ownerOnlyMode(), "new state file mode was not 0600") && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  bool stateLoadTightensExistingFile() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    {
      std::ofstream out(path, std::ios::trunc);
      out << "[calendar_credentials]\npersonal_password = \"secret\"\n";
    }
    std::error_code ec;
    std::filesystem::permissions(
        path,
        ownerOnlyMode() | std::filesystem::perms::group_read | std::filesystem::perms::others_read,
        std::filesystem::perm_options::replace,
        ec
    );

    StateStore store(path);
    store.load();

    bool ok = true;
    ok = expect(
             fileMode(path) == ownerOnlyMode(),
             "existing state file mode was not tightened to 0600"
         )
        && ok;
    ok =
        expect(
            store.stringValue("calendar_credentials", "personal_password").value_or("") == "secret",
            "secured state file did not load"
        )
        && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  void malformedStateIsPreserved() {
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-malformed-state"});
    const auto path = env.work() / "state.toml";
    constexpr std::string_view malformed = "[wallpaper_panel\nflatten = true\n";
    {
      std::ofstream out(path);
      TEST_CHECK(out << malformed);
    }
    StateStore store(path);
    store.load();
    TEST_CHECK(!store.parseError().empty());
    TEST_CHECK(!store.setBool("wallpaper_panel", "flatten", true));
    TEST_CHECK(!store.boolValue("wallpaper_panel", "flatten").has_value());
    TEST_CHECK(!store.setBool("wallpaper_panel", "flatten", true));
    TEST_CHECK(!store.setString("wallpaper_panel", "sort", "name"));
    TEST_CHECK(readText(path) == malformed);
    TEST_CHECK(!store.parseError().empty());

    {
      std::ofstream out(path);
      TEST_CHECK(out << "[wallpaper_panel]\n");
    }
    store.load();
    TEST_CHECK(store.parseError().empty());
    TEST_CHECK(store.setBool("wallpaper_panel", "flatten", true));
  }

  bool wrongTypeIsNotReadAsBool() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    std::filesystem::create_directories(dir);
    {
      std::ofstream out(path, std::ios::trunc);
      out << "[wallpaper_panel]\nflatten = \"yes\"\n";
    }

    StateStore store(path);
    store.load();

    bool ok = true;
    ok = expect(
             !store.boolValue("wallpaper_panel", "flatten").has_value(),
             "wrong type was read as bool"
         )
        && ok;
    ok = expect(store.setBool("wallpaper_panel", "flatten", true), "failed to replace wrong type")
        && ok;
    ok = expect(
             store.boolValue("wallpaper_panel", "flatten").value_or(false),
             "replacement bool was not visible"
         )
        && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  bool atomicWritePreservesSymlink() {
    const auto dir = uniqueTestDir();
    const auto targetDir = dir / "dotfiles";
    const auto target = targetDir / "settings.toml";
    const auto link = dir / "settings.toml";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(targetDir);

    {
      std::ofstream out(target, std::ios::trunc);
      out << "[theme]\nmode = \"dark\"\n";
    }
    std::filesystem::create_symlink(target, link);

    bool ok = true;
    ok = expect(
             writeTextFileAtomic(link, "[theme]\nmode = \"light\"\n"),
             "failed to write symlinked file"
         )
        && ok;
    ok = expect(
             std::filesystem::is_symlink(std::filesystem::symlink_status(link)),
             "settings symlink was replaced"
         )
        && ok;
    ok = expect(
             readText(target).contains("mode = \"light\""),
             "settings target content was not updated"
         )
        && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  bool stateStorePreservesSymlink() {
    const auto dir = uniqueTestDir();
    const auto targetDir = dir / "dotfiles";
    const auto target = targetDir / "state.toml";
    const auto link = dir / "state.toml";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(targetDir);

    {
      std::ofstream out(target, std::ios::trunc);
      out << "[wallpaper_panel]\nflatten = false\n";
    }
    std::filesystem::create_symlink(target, link);

    StateStore store(link);
    store.load();

    bool ok = true;
    ok = expect(
             store.setBool("wallpaper_panel", "flatten", true),
             "failed to update symlinked state"
         )
        && ok;
    ok = expect(
             std::filesystem::is_symlink(std::filesystem::symlink_status(link)),
             "state symlink was replaced"
         )
        && ok;
    ok = expect(readText(target).contains("flatten = true"), "state target content was not updated")
        && ok;
    ok =
        expect(fileMode(target) == ownerOnlyMode(), "state symlink target mode was not 0600") && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }

  bool stringMapAndSetValuesAtomicAndReadOnly() {
    const auto dir = uniqueTestDir();
    const auto path = dir / "state.toml";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);

    StateStore store(path);
    store.load();

    const std::pair<std::string_view, std::string_view> strings[]{
        {"default", "/wall/a.png"},
        {"last", "/wall/b.png"},
    };
    const std::pair<std::string_view, std::string_view> monitors[]{
        {"DP-1", "/wall/a.png"},
        {"HDMI-A-1", "/wall/b.png"},
    };

    bool ok = true;
    ok = expect(store.setValues("wallpaper", strings, "monitors", monitors), "setValues failed")
        && ok;
    // Empty or invalid inputs must fail without writing or corrupting existing state.
    const std::pair<std::string_view, std::string_view> invalidKey[]{{"BadKey", "/x.png"}};
    ok = expect(!store.setValues("wallpaper", invalidKey), "invalid key accepted by setValues")
        && ok;

    const auto readMap = store.stringMap("wallpaper", "monitors");
    ok = expect(readMap.size() == 2, "stringMap entry count mismatch") && ok;
    ok = expect(readMap.at("DP-1") == "/wall/a.png", "DP-1 entry mismatch") && ok;
    ok = expect(readMap.at("HDMI-A-1") == "/wall/b.png", "HDMI-A-1 entry mismatch") && ok;
    ok = expect(
             store.stringValue("wallpaper", "default").value_or("") == "/wall/a.png",
             "default mismatch"
         )
        && ok;
    ok = expect(
             store.stringValue("wallpaper", "last").value_or("") == "/wall/b.png",
             "last mismatch"
         )
        && ok;

    // loadReadOnly must read state without modifying existing file permissions.
    std::error_code ec;
    const auto looseMode = ownerOnlyMode() | std::filesystem::perms::group_read;
    std::filesystem::permissions(path, looseMode, std::filesystem::perm_options::replace, ec);
    StateStore reader(path);
    reader.loadReadOnly();
    ok = expect(fileMode(path) == looseMode, "loadReadOnly altered file permissions") && ok;
    ok = expect(
             reader.stringMap("wallpaper", "monitors").at("DP-1") == "/wall/a.png",
             "loadReadOnly missed monitor"
         )
        && ok;

    std::filesystem::remove_all(dir);
    return ok;
  }
} // namespace

int main() {
  malformedStateIsPreserved();
  stringArraysRoundTripAndRejectInvalidState();
  bool ok = true;
  ok = boolStateRoundTrips() && ok;
  ok = stateFileIsOwnerOnlyOnCreate() && ok;
  ok = stateLoadTightensExistingFile() && ok;
  ok = wrongTypeIsNotReadAsBool() && ok;
  ok = atomicWritePreservesSymlink() && ok;
  ok = stateStorePreservesSymlink() && ok;
  ok = stringMapAndSetValuesAtomicAndReadOnly() && ok;
  return ok ? 0 : 1;
}
