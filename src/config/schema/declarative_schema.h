#pragma once

#include "config/config_monitor.h"
#include "config/config_sources.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace nythera::config {

  inline constexpr int kDeclarativeSchemaVersion = 1;

  enum class SchemaLoadStatus : std::uint8_t {
    Ok,
    NotFound,
    UnsupportedVersion,
    Malformed,
  };

  struct SchemaDiscoveryContext {
    std::string envOverrideDir;
    std::filesystem::path executablePath;
    std::filesystem::path installPrefix;
    std::filesystem::path installDatadir;
    std::vector<std::filesystem::path> xdgDataDirs;
  };

  class DeclarativeConfigSchema {
  public:
    DeclarativeConfigSchema() = default;

    [[nodiscard]] int schemaVersion() const noexcept { return m_schemaVersion; }
    [[nodiscard]] const std::string& appId() const noexcept { return m_appId; }
    [[nodiscard]] const std::string& displayName() const noexcept { return m_displayName; }
    [[nodiscard]] const std::string& errorLabel() const noexcept { return m_errorLabel; }

    [[nodiscard]] std::optional<ConfigurationProblem>
    validate(const SourcedMergeResult& loaded) const;
    [[nodiscard]] const toml::node* defaultValue(const ConfigKeyPath& path) const;
    [[nodiscard]] std::vector<ConfigKeyPath>
    keysForCategory(std::string_view category, bool resettableOnly = false) const;
    [[nodiscard]] std::vector<ConfigKeyPath> allResettableKeys() const;

    struct LoadResult;
    [[nodiscard]] static LoadResult loadFromFile(const std::filesystem::path& path);
    [[nodiscard]] static LoadResult
    parseJson(std::string_view jsonText, const std::filesystem::path& originPath = {});

  private:
    friend class DeclarativeSchemaParser;
    struct Impl;
    std::shared_ptr<const Impl> m_impl;
    int m_schemaVersion = 0;
    std::string m_appId;
    std::string m_displayName;
    std::string m_errorLabel;
  };

  struct DeclarativeConfigSchema::LoadResult {
    SchemaLoadStatus status = SchemaLoadStatus::Malformed;
    std::optional<DeclarativeConfigSchema> schema;
    int foundVersion = 0;
    std::filesystem::path path;
    std::string error;

    [[nodiscard]] bool ok() const noexcept {
      return status == SchemaLoadStatus::Ok && schema.has_value();
    }
  };

  using SchemaLoadResult = DeclarativeConfigSchema::LoadResult;

  [[nodiscard]] std::filesystem::path
  discoverAppConfigSchemaPath(std::string_view appId, const SchemaDiscoveryContext& context);

  [[nodiscard]] std::filesystem::path discoverAppConfigSchemaPath(std::string_view appId);

  [[nodiscard]] bool isExecutableInstalled(
      std::string_view executableName,
      std::string_view pathEnv = {},
      const std::vector<std::filesystem::path>& extraDirs = {}
  );

  struct DeclarativeValidatorOptions {
    std::string appId;
    std::string displayName;
    std::filesystem::path configDir;
    std::function<std::filesystem::path()> resolveSchemaPath;
    std::function<bool()> isApplicationInstalled;
    bool requireSchema = false;
    bool trustAttestedWrites = false;
  };

  [[nodiscard]] ApplicationConfigMonitor::Validator
  makeDeclarativeAppConfigValidator(DeclarativeValidatorOptions options);

} // namespace nythera::config
