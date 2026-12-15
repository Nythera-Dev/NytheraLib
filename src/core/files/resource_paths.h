#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace paths {

  struct AssetResolutionContext {
    std::string envOverride;
    std::filesystem::path executablePath;
    std::filesystem::path installPrefix;
    std::filesystem::path installDatadir;
    std::filesystem::path bundleDirectory{"assets"};
    std::vector<std::filesystem::path> markers;
  };

  struct SharedAssetResolutionContext {
    std::string envOverride;
    std::filesystem::path libraryPath;
    std::filesystem::path installPrefix;
    std::filesystem::path installDatadir;
  };

  // Set the application installation paths before resolving assets.
  void setInstallPaths(std::string_view prefix, std::string_view datadir);
  [[nodiscard]] const std::filesystem::path& installPrefix() noexcept;
  [[nodiscard]] const std::filesystem::path& installDatadir() noexcept;

  // Application supplies its private asset bundle directory and marker files.
  void setPrivateAssets(
      std::filesystem::path bundleDirectory,
      std::vector<std::filesystem::path> markers
  );

  [[nodiscard]] const std::filesystem::path& assetsRoot();
  [[nodiscard]] std::filesystem::path assetPath(std::string_view relativePath);

  [[nodiscard]] const std::filesystem::path& sharedAssetsRoot();
  [[nodiscard]] std::filesystem::path sharedAssetPath(std::string_view relativePath);

  [[nodiscard]] std::filesystem::path
  resolveApplicationAssetsRoot(const AssetResolutionContext& context);
  [[nodiscard]] std::filesystem::path
  resolveSharedAssetsRoot(const SharedAssetResolutionContext& context);

} // namespace paths
