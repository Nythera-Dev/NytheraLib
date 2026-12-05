#pragma once

#include "util/file_utils.h"

#include <string_view>

namespace FileUtils {

  enum class Application { Shell, Files };
  inline constexpr std::string_view kShellSystemConfigSubdir = "nythera/shell";

  namespace detail {
    [[nodiscard]] inline std::string scopedDir(std::string base, Application application) {
      if (!base.empty()) {
        base += application == Application::Shell ? "/shell" : "/files";
      }
      return base;
    }

    [[nodiscard]] inline std::string sharedDir(std::string base) {
      if (!base.empty()) {
        base += "/shared";
      }
      return base;
    }
  } // namespace detail

  [[nodiscard]] inline std::string applicationConfigDir(Application application) {
    return detail::scopedDir(configDir(), application);
  }

  [[nodiscard]] inline std::string applicationStateDir(Application application) {
    return detail::scopedDir(stateDir(), application);
  }

  [[nodiscard]] inline std::string applicationCacheDir(Application application) {
    return detail::scopedDir(cacheDir(), application);
  }

  [[nodiscard]] inline std::string applicationDataDir(Application application) {
    return detail::scopedDir(dataDir(), application);
  }

  [[nodiscard]] inline std::string sharedConfigDir() { return detail::sharedDir(configDir()); }
  [[nodiscard]] inline std::string sharedStateDir() { return detail::sharedDir(stateDir()); }
  [[nodiscard]] inline std::string sharedCacheDir() { return detail::sharedDir(cacheDir()); }
  [[nodiscard]] inline std::string sharedDataDir() { return detail::sharedDir(dataDir()); }

  [[nodiscard]] inline std::string sharedThemeConfigPath() {
    const std::string base = sharedConfigDir();
    return base.empty() ? base : base + "/theme.toml";
  }

} // namespace FileUtils
