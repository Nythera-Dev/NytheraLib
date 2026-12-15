#include "core/files/resource_paths.h"

#include "core/log.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <dlfcn.h>
#include <optional>
#include <string>
#include <system_error>
#include <unistd.h>
#include <utility>
#include <vector>

namespace paths {

  namespace {

    constexpr Logger kLog("paths");
    std::filesystem::path s_privateBundleDirectory;
    std::vector<std::filesystem::path> s_privateMarkers;

    struct InstallPaths {
      std::filesystem::path prefix{NYTHERA_INSTALL_PREFIX};
      std::filesystem::path datadir{NYTHERA_INSTALL_DATADIR};
    };

    InstallPaths& installPaths() {
      static InstallPaths paths;
      return paths;
    }

    std::filesystem::path joinInstalledSubdir(
        const std::filesystem::path& prefix,
        const std::filesystem::path& datadir,
        std::string_view appDir,
        std::string_view bundleDir
    ) {
      if (datadir.is_absolute()) {
        return datadir / appDir / bundleDir;
      }
      return prefix / datadir / appDir / bundleDir;
    }

    std::filesystem::path installedSharedAssetsRoot(
        const std::filesystem::path& prefix,
        const std::filesystem::path& datadir
    ) {
      return joinInstalledSubdir(prefix, datadir, "nythera-lib", "assets");
    }

    bool isSharedAssetRoot(const std::filesystem::path& root) {
      if (root.empty()) {
        return false;
      }

      std::error_code ec;
      return std::filesystem::is_regular_file(root / "fonts" / "NytheraDisplay-Regular.ttf", ec)
          && std::filesystem::is_regular_file(root / "fonts" / "nythera-tabler.ttf", ec)
          && std::filesystem::is_regular_file(root / "fonts" / "tabler.json", ec)
          && std::filesystem::is_regular_file(root / "translations" / "en.json", ec);
    }

    std::optional<std::filesystem::path> executablePath() {
      std::array<char, 4096> buffer{};
      const ssize_t count = ::readlink("/proc/self/exe", buffer.data(), buffer.size() - 1);
      if (count <= 0 || static_cast<std::size_t>(count) >= buffer.size() - 1) {
        return std::nullopt;
      }

      buffer[static_cast<std::size_t>(count)] = '\0';
      return std::filesystem::path(buffer.data());
    }

    std::optional<std::filesystem::path> libraryPath() {
      Dl_info info{};
      if (::dladdr(reinterpret_cast<const void*>(&sharedAssetsRoot), &info) == 0
          || info.dli_fname == nullptr
          || info.dli_fname[0] == '\0') {
        return std::nullopt;
      }
      std::error_code ec;
      const std::filesystem::path candidate(info.dli_fname);
      const auto resolved = std::filesystem::weakly_canonical(candidate, ec);
      return (!ec && !resolved.empty()) ? std::optional<std::filesystem::path>(resolved)
                                        : std::optional<std::filesystem::path>(candidate);
    }

    std::string envString(const char* name) {
      const char* value = std::getenv(name);
      return (value != nullptr && value[0] != '\0') ? std::string(value) : std::string{};
    }

    void appendUnique(
        std::vector<std::filesystem::path>& candidates,
        const std::filesystem::path& candidate
    ) {
      if (candidate.empty()) {
        return;
      }
      if (!std::ranges::contains(candidates, candidate)) {
        candidates.push_back(candidate);
      }
    }

    std::vector<std::filesystem::path>
    sharedAssetCandidates(const SharedAssetResolutionContext& context) {
      std::vector<std::filesystem::path> candidates;

      if (!context.libraryPath.empty()) {
        const std::filesystem::path libDir = context.libraryPath.parent_path();
        const std::filesystem::path parentDir = libDir.parent_path();
        const std::filesystem::path grandParentDir = parentDir.parent_path();

        if (!context.installDatadir.empty() && !context.installDatadir.is_absolute()) {
          appendUnique(candidates, parentDir / context.installDatadir / "nythera-lib" / "assets");
          appendUnique(
              candidates,
              grandParentDir / context.installDatadir / "nythera-lib" / "assets"
          );
        }
        appendUnique(candidates, parentDir / "share" / "nythera-lib" / "assets");
        appendUnique(candidates, grandParentDir / "share" / "nythera-lib" / "assets");
        appendUnique(candidates, libDir / "assets");
        appendUnique(candidates, parentDir / "assets");
      }

      appendUnique(
          candidates,
          installedSharedAssetsRoot(context.installPrefix, context.installDatadir)
      );
      return candidates;
    }

    std::filesystem::path resolveRuntimeAssetsRoot() {
      const AssetResolutionContext context{
          .envOverride = envString("NYTHERA_ASSETS_DIR"),
          .executablePath = executablePath().value_or(std::filesystem::path{}),
          .installPrefix = installPaths().prefix,
          .installDatadir = installPaths().datadir,
          .bundleDirectory = s_privateBundleDirectory,
          .markers = s_privateMarkers,
      };
      return resolveApplicationAssetsRoot(context);
    }

    std::filesystem::path resolveRuntimeSharedAssetsRoot() {
      const SharedAssetResolutionContext context{
          .envOverride = envString("NYTHERA_LIB_ASSETS_DIR"),
          .libraryPath = libraryPath().value_or(std::filesystem::path{}),
          .installPrefix = std::filesystem::path(NYTHERA_LIB_INSTALL_PREFIX),
          .installDatadir = std::filesystem::path(NYTHERA_LIB_INSTALL_DATADIR),
      };
      return resolveSharedAssetsRoot(context);
    }

  } // namespace

  std::filesystem::path resolveApplicationAssetsRoot(const AssetResolutionContext& context) {
    if (context.bundleDirectory.empty() || context.markers.empty()) {
      kLog.warn("application private asset locations were not configured");
      return {};
    }
    const auto valid = [&](const std::filesystem::path& root) {
      if (root.empty() || context.markers.empty())
        return false;
      std::error_code ec;
      for (const auto& marker : context.markers) {
        if (!std::filesystem::is_regular_file(root / marker, ec) || ec)
          return false;
      }
      return true;
    };
    if (!context.envOverride.empty()) {
      const std::filesystem::path overridePath(context.envOverride);
      if (valid(overridePath)) {
        kLog.debug("using application assets from {}", overridePath.string());
        return overridePath;
      }
      kLog.warn(
          "NYTHERA_ASSETS_DIR is not a valid application asset bundle: {}",
          overridePath.string()
      );
    }
    std::vector<std::filesystem::path> candidates;
    if (!context.executablePath.empty()) {
      const auto exeDir = context.executablePath.parent_path();
      appendUnique(candidates, exeDir / context.bundleDirectory);
      appendUnique(candidates, exeDir.parent_path() / context.bundleDirectory);
      if (!context.installDatadir.empty() && !context.installDatadir.is_absolute())
        appendUnique(
            candidates,
            exeDir.parent_path() / context.installDatadir / "nythera" / context.bundleDirectory
        );
      appendUnique(
          candidates,
          exeDir.parent_path() / "share" / "nythera" / context.bundleDirectory
      );
    }
    appendUnique(
        candidates,
        joinInstalledSubdir(
            context.installPrefix,
            context.installDatadir,
            "nythera",
            context.bundleDirectory.string()
        )
    );
    for (const auto& candidate : candidates) {
      if (valid(candidate)) {
        kLog.debug("using application assets from {}", candidate.string());
        return candidate;
      }
    }
    const auto fallback = joinInstalledSubdir(
        context.installPrefix,
        context.installDatadir,
        "nythera",
        context.bundleDirectory.string()
    );
    kLog.warn(
        "could not locate a valid application asset bundle; defaulting to {}",
        fallback.string()
    );
    return fallback;
  }

  std::filesystem::path resolveSharedAssetsRoot(const SharedAssetResolutionContext& context) {
    if (!context.envOverride.empty()) {
      const std::filesystem::path overridePath(context.envOverride);
      if (isSharedAssetRoot(overridePath)) {
        kLog.debug("using NytheraLib assets from {}", overridePath.string());
        return overridePath;
      }
      kLog.warn(
          "NYTHERA_LIB_ASSETS_DIR is not a valid NytheraLib asset bundle: {}",
          overridePath.string()
      );
    }

    for (const auto& candidate : sharedAssetCandidates(context)) {
      if (isSharedAssetRoot(candidate)) {
        kLog.debug("using NytheraLib assets from {}", candidate.string());
        return candidate;
      }
    }

    const std::filesystem::path fallback =
        installedSharedAssetsRoot(context.installPrefix, context.installDatadir);
    kLog.warn(
        "could not locate a valid NytheraLib asset bundle; defaulting to {}",
        fallback.string()
    );
    return fallback;
  }

  void setInstallPaths(std::string_view prefix, std::string_view datadir) {
    installPaths() = {std::filesystem::path(prefix), std::filesystem::path(datadir)};
  }

  const std::filesystem::path& installPrefix() noexcept { return installPaths().prefix; }

  const std::filesystem::path& installDatadir() noexcept { return installPaths().datadir; }

  void setPrivateAssets(
      std::filesystem::path bundleDirectory,
      std::vector<std::filesystem::path> markers
  ) {
    s_privateBundleDirectory = std::move(bundleDirectory);
    s_privateMarkers = std::move(markers);
  }

  const std::filesystem::path& assetsRoot() {
    static const std::filesystem::path s_root = resolveRuntimeAssetsRoot();
    return s_root;
  }

  std::filesystem::path assetPath(std::string_view relativePath) {
    const auto& root = assetsRoot();
    return root.empty() ? root : root / relativePath;
  }

  const std::filesystem::path& sharedAssetsRoot() {
    static const std::filesystem::path s_root = resolveRuntimeSharedAssetsRoot();
    return s_root;
  }

  std::filesystem::path sharedAssetPath(std::string_view relativePath) {
    return sharedAssetsRoot() / std::filesystem::path(std::string(relativePath));
  }

} // namespace paths
