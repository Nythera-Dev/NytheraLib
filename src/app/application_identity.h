#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace internal_apps {
  struct InternalAppDefinition {
    std::string appId;
    std::string windowTitle;
    std::string displayName;
    std::string iconAssetPath;
  };
} // namespace internal_apps

struct ApplicationRuntimeIdentity {
  std::string id;
  std::string name;
  std::string lockScope;
  std::filesystem::path privateAssetsDirectory;
  std::vector<std::filesystem::path> privateAssetMarkers;
  std::vector<internal_apps::InternalAppDefinition> internalWindows;
  bool requireIconFont = true;
};

// Set once during process startup, before resolving application assets.
void setApplicationRuntimeIdentity(ApplicationRuntimeIdentity identity);
[[nodiscard]] const ApplicationRuntimeIdentity& applicationIdentity() noexcept;
