#include "config/config_merge.h"
#include "config/schema/declarative_schema.h"
#include "core/files/resource_paths.h"
#include "test_isolation.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace {
  namespace fs = std::filesystem;
  using namespace nythera::config;

  void writeFile(const fs::path& path, std::string_view content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    TEST_CHECK(out << content);
  }

  void advanceMtime(const fs::path& path, fs::file_time_type from) {
    std::error_code ec;
    fs::last_write_time(path, from + std::chrono::seconds(2), ec);
    TEST_CHECK(!ec);
  }

  void testVersionAndMalformedSchemaHandling() {
    {
      const auto res = DeclarativeConfigSchema::parseJson("{ invalid json");
      TEST_CHECK(!res.ok());
      TEST_CHECK(res.status == SchemaLoadStatus::Malformed);
    }
    {
      const auto res = DeclarativeConfigSchema::parseJson(R"({"app_id":"sample","sections":{}})");
      TEST_CHECK(!res.ok());
      TEST_CHECK(res.status == SchemaLoadStatus::Malformed);
    }
    {
      const auto res = DeclarativeConfigSchema::parseJson(
          R"({"schema_version": 99, "app_id":"sample", "sections":{}})"
      );
      TEST_CHECK(!res.ok());
      TEST_CHECK(res.status == SchemaLoadStatus::UnsupportedVersion);
      TEST_CHECK(res.foundVersion == 99);
    }
    {
      const auto res = DeclarativeConfigSchema::parseJson(
          R"({"schema_version": 0, "app_id":"sample", "sections":{}})"
      );
      TEST_CHECK(!res.ok());
      TEST_CHECK(res.status == SchemaLoadStatus::UnsupportedVersion);
    }
    {
      const auto res = DeclarativeConfigSchema::loadFromFile("/nonexistent/nythera/schema.json");
      TEST_CHECK(!res.ok());
      TEST_CHECK(res.status == SchemaLoadStatus::NotFound);
    }
  }

  void testFieldTypesDefaultsCategoriesAndValidation() {
    const auto parsed = DeclarativeConfigSchema::parseJson(R"({
      "schema_version": 1,
      "app_id": "sample",
      "display_name": "Sample App",
      "error_label": "Sample",
      "sections": {
        "main": {
          "fields": {
            "enabled": { "type": "bool", "default": true, "category": "general" },
            "count": { "type": "int", "min": 1, "max": 10, "default": 5, "category": "general" },
            "mode": { "type": "enum", "values": ["a", "b"], "default": "a", "category": "general" },
            "ratio": { "type": "number", "min": 0.5, "max": 2.0, "default": 1.0, "category": "general" },
            "label": { "type": "string", "non_empty_trimmed": true, "category": "general" },
            "folder": { "type": "path", "allow_empty": true, "require_absolute": true, "default": "", "category": "general" },
            "fmt": { "type": "strftime_format", "default": "%Y-%m-%d", "category": "general" },
            "tags": { "type": "string_array", "category": "general", "resettable": false },
            "widths": {
              "type": "csv_number_list",
              "allowed_counts": [2, 3],
              "min": 0.0,
              "max": 1000.0,
              "zero_allowed_indices": [0],
              "category": "view"
            },
            "layout": {
              "type": "csv_toggle_permutation",
              "tokens": ["Name", "Size", "Date"],
              "optional_prefix": "-",
              "required_visible": ["Name"],
              "required_hidden": ["Date"],
              "category": "view"
            },
            "views": {
              "type": "table_map",
              "key_rule": "literal_or_normalized_absolute_path",
              "allowed_literals": ["home"],
              "field_refs": ["enabled", "count"],
              "category": "view"
            },
            "items": {
              "type": "table_map",
              "key_rule": "non_empty",
              "required_keys": ["path", "label"],
              "value_fields": {
                "path": { "type": "path", "allow_empty": false, "require_absolute": true },
                "label": { "type": "string" },
                "order": { "type": "int", "min": 0 }
              },
              "category": "general",
              "resettable": false
            }
          }
        },
        "theme": {
          "fields": {
            "colors": {
              "type": "table_map",
              "key_rule": "palette_role",
              "value_type": { "type": "hex_color" },
              "category": "appearance"
            }
          }
        }
      }
    })");
    TEST_CHECK(parsed.ok());
    const auto& schema = *parsed.schema;

    TEST_CHECK(schema.defaultValue({"main", "enabled"})->value_exact<bool>() == true);
    TEST_CHECK(schema.defaultValue({"main", "count"})->value_exact<std::int64_t>() == 5);
    TEST_CHECK(schema.defaultValue({"main", "tags"}) == nullptr);

    const auto generalAll = schema.keysForCategory("general", false);
    TEST_CHECK(generalAll.size() == 9);
    const auto generalResettable = schema.keysForCategory("general", true);
    TEST_CHECK(generalResettable.size() == 7);
    const auto allResettable = schema.allResettableKeys();
    TEST_CHECK(allResettable.size() == 11);

    const nythera::test::ScopedTestEnv env({.prefix = "declarative-schema-types"});
    const fs::path configDir = env.config() / "sample";

    writeFile(configDir / "config.toml", R"(
      [main]
      enabled = false
      count = 7
      mode = "b"
      ratio = 1.5
      label = "ok"
      folder = "/tmp"
      fmt = "%H:%M"
      tags = ["one", "two"]
      widths = "0,120,200"
      layout = "Name,Size,-Date"

      [main.views.home]
      enabled = true
      count = 3

      [main.items.one]
      path = "/tmp"
      label = "Tmp"
      order = 1

      [theme.colors]
      primary = "#112233"
    )");
    TEST_CHECK(!schema.validate(mergeConfigWithSources(configDir.string())).has_value());

    writeFile(configDir / "config.toml", "[main]\ncount = 99\n");
    const auto badCount = schema.validate(mergeConfigWithSources(configDir.string()));
    TEST_CHECK(badCount.has_value() && badCount->message == "Invalid Sample setting 'main.count'");

    writeFile(configDir / "config.toml", "[main]\nlayout = \"-Name,Size,-Date\"\n");
    TEST_CHECK(schema.validate(mergeConfigWithSources(configDir.string())).has_value());

    writeFile(configDir / "config.toml", "[theme.colors]\nprimary = \"not-hex\"\n");
    TEST_CHECK(schema.validate(mergeConfigWithSources(configDir.string())).has_value());
  }

  void testLiveReloadAndInstalledVsMissingBehavior() {
    const nythera::test::ScopedTestEnv env({.prefix = "declarative-schema-live"});
    const fs::path configDir = env.config() / "sample";
    const fs::path schemaDir = env.work() / "schemas";
    const fs::path schemaPath = schemaDir / "sample.json";
    writeFile(configDir / "config.toml", "[main]\nalpha = true\n");

    // 1. App not installed + missing schema -> syntax checked, semantic passes through.
    {
      const auto validator = makeDeclarativeAppConfigValidator({
          .appId = "sample",
          .displayName = "Sample App",
          .configDir = configDir,
          .resolveSchemaPath = [&] { return fs::exists(schemaPath) ? schemaPath : fs::path{}; },
          .isApplicationInstalled = [] { return false; },
      });
      TEST_CHECK(!validator(mergeConfigWithSources(configDir.string())).has_value());

      writeFile(configDir / "config.toml", "[main\nalpha = true\n");
      TEST_CHECK(validator(mergeConfigWithSources(configDir.string())).has_value());
      writeFile(configDir / "config.toml", "[main]\nalpha = true\n");
    }

    // 2. App IS installed + missing schema -> MUST report ConfigurationProblem (never silently
    // disable).
    {
      const auto validator = makeDeclarativeAppConfigValidator({
          .appId = "sample",
          .displayName = "Sample App",
          .configDir = configDir,
          .resolveSchemaPath = [&] { return fs::exists(schemaPath) ? schemaPath : fs::path{}; },
          .isApplicationInstalled = [] { return true; },
      });
      const auto problem = validator(mergeConfigWithSources(configDir.string()));
      TEST_CHECK(problem.has_value());
      TEST_CHECK(problem->message == "Configuration schema for Sample App is missing");
    }

    // 3. Live reload without recreating validator, plus unsupported version error reporting.
    bool installed = true;
    const auto liveValidator = makeDeclarativeAppConfigValidator({
        .appId = "sample",
        .displayName = "Sample App",
        .configDir = configDir,
        .resolveSchemaPath = [&] { return fs::exists(schemaPath) ? schemaPath : fs::path{}; },
        .isApplicationInstalled = [&] { return installed; },
    });

    writeFile(schemaPath, R"({
      "schema_version": 1,
      "app_id": "sample",
      "sections": { "main": { "fields": { "alpha": { "type": "bool" } } } }
    })");
    TEST_CHECK(!liveValidator(mergeConfigWithSources(configDir.string())).has_value());

    writeFile(configDir / "config.toml", "[main]\nalpha = true\nbeta = 42\n");
    TEST_CHECK(liveValidator(mergeConfigWithSources(configDir.string())).has_value());

    // Update schema on disk; ensure mtime/size changes and liveValidator detects it without
    // restart.
    const auto schemaMtime = fs::last_write_time(schemaPath);
    writeFile(schemaPath, R"({
      "schema_version": 1,
      "app_id": "sample",
      "sections": {
        "main": {
          "fields": {
            "alpha": { "type": "bool" },
            "beta": { "type": "int", "min": 1, "max": 100 }
          }
        }
      }
    })");
    advanceMtime(schemaPath, schemaMtime);
    TEST_CHECK(!liveValidator(mergeConfigWithSources(configDir.string())).has_value());

    // Unsupported version on disk is reported rather than silently ignored.
    const auto updatedSchemaMtime = fs::last_write_time(schemaPath);
    writeFile(schemaPath, R"({"schema_version": 2, "app_id": "sample", "sections": {}})");
    advanceMtime(schemaPath, updatedSchemaMtime);
    const auto versionProblem = liveValidator(mergeConfigWithSources(configDir.string()));
    TEST_CHECK(versionProblem.has_value());
    TEST_CHECK(versionProblem->message.contains("Unsupported schema_version 2"));
  }

  void testSchemaDiscoveryPrecedence() {
    const nythera::test::ScopedTestEnv env({.prefix = "declarative-schema-discover"});
    const fs::path envDir = env.work() / "env";
    const fs::path exeDir = env.work() / "bin";
    const fs::path xdgDir = env.work() / "xdg";
    const fs::path installDir = env.work() / "install";

    writeFile(installDir / "share" / "nythera" / "config-schemas" / "demo.json", "{}");
    writeFile(xdgDir / "nythera" / "config-schemas" / "demo.json", "{}");
    writeFile(exeDir / "config-schemas" / "demo.json", "{}");
    writeFile(envDir / "demo.json", "{}");

    SchemaDiscoveryContext ctx{
        .envOverrideDir = envDir.string(),
        .executablePath = exeDir / "app",
        .installPrefix = installDir,
        .installDatadir = "share",
        .xdgDataDirs = {xdgDir},
    };
    TEST_CHECK(discoverAppConfigSchemaPath("demo", ctx) == envDir / "demo.json");

    ctx.envOverrideDir.clear();
    TEST_CHECK(discoverAppConfigSchemaPath("demo", ctx) == exeDir / "config-schemas" / "demo.json");

    fs::remove(exeDir / "config-schemas" / "demo.json");
    TEST_CHECK(
        discoverAppConfigSchemaPath("demo", ctx)
        == xdgDir / "nythera" / "config-schemas" / "demo.json"
    );

    fs::remove(xdgDir / "nythera" / "config-schemas" / "demo.json");
    TEST_CHECK(
        discoverAppConfigSchemaPath("demo", ctx)
        == installDir / "share" / "nythera" / "config-schemas" / "demo.json"
    );
  }

  void testUserSchemaDiscovery() {
    const nythera::test::ScopedTestEnv env({.prefix = "declarative-schema-user"});
    using nythera::test::ScopedEnvVar;
    const auto* const filename = "storage-path-test.json";
    const auto relative = fs::path("nythera/shared/config-schemas") / filename;
    const auto xdg = env.work() / "xdg";
    const auto overrideDir = env.work() / "schemas";
    writeFile(xdg / relative, "{}");
    writeFile(env.data() / relative, "{}");
    writeFile(overrideDir / filename, "{}");
    const ScopedEnvVar xdgData("XDG_DATA_HOME", xdg.string());
    const ScopedEnvVar schemaOverride("NYTHERA_CONFIG_SCHEMAS_DIR", overrideDir.string());
    TEST_CHECK(discoverAppConfigSchemaPath("storage-path-test") == overrideDir / filename);
    const ScopedEnvVar noSchemaOverride("NYTHERA_CONFIG_SCHEMAS_DIR", nullptr);
    TEST_CHECK(discoverAppConfigSchemaPath("storage-path-test") == env.data() / relative);
    const ScopedEnvVar noDataOverride("NYTHERA_DATA_HOME", nullptr);
    TEST_CHECK(discoverAppConfigSchemaPath("storage-path-test") == xdg / relative);
  }

  void testRuntimeInstallPathDiscoveryAndLiveReload() {
    const nythera::test::ScopedTestEnv env({.prefix = "declarative-schema-install"});
    const auto origPrefix = paths::installPrefix().string();
    const auto origDatadir = paths::installDatadir().string();

    const fs::path installRoot = env.work() / "install-prefix";
    const fs::path schemaPath = installRoot / "share" / "nythera" / "config-schemas" / "files.json";
    writeFile(schemaPath, R"({
      "schema_version": 1,
      "app_id": "files",
      "sections": {
        "files": {
          "fields": {
            "alpha": { "type": "int", "min": 1, "max": 5 }
          }
        }
      }
    })");

    paths::setInstallPaths(installRoot.string(), "share");
    TEST_CHECK(discoverAppConfigSchemaPath("files") == schemaPath);

    const fs::path configDir = env.work() / "files-cfg";
    writeFile(configDir / "config.toml", "[files]\nalpha = 10\n");

    auto validator = makeDeclarativeAppConfigValidator({
        .appId = "files",
        .displayName = "Nythera Files",
        .configDir = configDir,
        .requireSchema = true,
    });
    const auto initialProblem = validator(mergeConfigWithSources(configDir.string()));
    TEST_CHECK(initialProblem.has_value());

    const auto schemaMtime = fs::last_write_time(schemaPath);
    writeFile(schemaPath, R"({
      "schema_version": 1,
      "app_id": "files",
      "sections": {
        "files": {
          "fields": {
            "alpha": { "type": "int", "min": 1, "max": 20 }
          }
        }
      }
    })");
    advanceMtime(schemaPath, schemaMtime);
    const auto updatedProblem = validator(mergeConfigWithSources(configDir.string()));
    TEST_CHECK(!updatedProblem.has_value());

    paths::setInstallPaths(origPrefix, origDatadir);
  }

} // namespace

int main() {
  return nythera::test::runTest([] {
    testVersionAndMalformedSchemaHandling();
    testFieldTypesDefaultsCategoriesAndValidation();
    testLiveReloadAndInstalledVsMissingBehavior();
    testSchemaDiscoveryPrecedence();
    testUserSchemaDiscovery();
    testRuntimeInstallPathDiscoveryAndLiveReload();
  });
}
