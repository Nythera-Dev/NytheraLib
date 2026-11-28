#include "config/files_config_validator.h"

#include "config/schema/declarative_schema.h"

namespace nythera::config {

  std::optional<ConfigurationProblem> validateFilesConfiguration(const SourcedMergeResult& loaded) {
    static const auto validator = makeDeclarativeAppConfigValidator({
        .appId = "files",
        .displayName = "Nythera Files",
        .requireSchema = true,
    });
    return validator(loaded);
  }

} // namespace nythera::config
