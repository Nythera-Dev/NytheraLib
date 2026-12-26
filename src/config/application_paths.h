#pragma once

#include "util/file_utils.h"

#include <string_view>

namespace FileUtils {

  namespace detail {
    [[nodiscard]] inline std::string scopedDir(std::string base, std::string_view scope) {
      if (!base.empty()) {
        base += '/';
        base += scope;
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

  [[nodiscard]] inline std::string applicationConfigDir(std::string_view scope) {
    return detail::scopedDir(configDir(), scope);
  }

  [[nodiscard]] inline std::string applicationStateDir(std::string_view scope) {
    return detail::scopedDir(stateDir(), scope);
  }

  [[nodiscard]] inline std::string
  applicationCacheDir(std::string_view scope, bool requireAbsolute = false) {
    return detail::scopedDir(cacheDir(requireAbsolute), scope);
  }

  [[nodiscard]] inline std::string applicationDataDir(std::string_view scope) {
    return detail::scopedDir(dataDir(), scope);
  }

  [[nodiscard]] inline std::string sharedConfigDir() { return detail::sharedDir(configDir()); }
  [[nodiscard]] inline std::string sharedStateDir() { return detail::sharedDir(stateDir()); }
  [[nodiscard]] inline std::string sharedCacheDir(bool requireAbsolute = false) {
    return detail::sharedDir(cacheDir(requireAbsolute));
  }
  [[nodiscard]] inline std::string sharedDataDir() { return detail::sharedDir(dataDir()); }

  [[nodiscard]] inline std::string sharedThemeConfigPath() {
    const std::string base = sharedConfigDir();
    return base.empty() ? base : base + "/theme.toml";
  }

} // namespace FileUtils
