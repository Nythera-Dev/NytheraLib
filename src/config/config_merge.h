#pragma once

#include "config/config_origins.h"
#include "config/config_sources.h"
#include "config/schema/diagnostics.h"
#include "core/toml.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace nythera::config {
  void deepMerge(toml::table& base, const toml::table& overlay, ArrayMergeRule rule = {});

  // Result of merging all config-dir files, including any pulled in via [include].
  struct MergeResult {
    // The merged TOML with every file's [include] table stripped out.
    toml::table merged;
    // Every file actually loaded (root + included), canonicalized, in load order.
    std::vector<std::filesystem::path> loadedFiles;
    // Directories named directly in an [include].files list (canonicalized).
    // Used to watch for newly-created *.toml within them.
    std::vector<std::filesystem::path> includeDirs;
    // First file access, parse or missing-include error, empty if none. The text
    // carries no location; firstErrorOrigin has it.
    std::string firstError;
    schema::SourceOrigin firstErrorOrigin;
    // Source position of every merged key. `merged` cannot carry it: toml++
    // drops source regions on copy.
    ConfigOriginIndex origins;
  };

  // Scans `configDir` for *.toml (alphabetical) and merges them, honoring each
  // file's optional [include] table:
  //   - [include].files lists extra files and directories to pull in. A file's
  //     includes are merged first (a reusable base); the file's own body then
  //     overlays on top (host wins). Relative paths resolve against the including
  //     file's own directory; ~, $VAR and ${VAR} are expanded.
  //   - [include].autoload = false in a root file restricts the load set to only
  //     the root file(s) that set it (plus their recursive includes).
  // Each file is loaded at most once; cycles are warned and skipped. The caller is
  // responsible for overlaying settings.toml afterwards (it is never include-expanded).
  [[nodiscard]] MergeResult mergeConfigWithIncludes(std::string_view configDir);
  [[nodiscard]] MergeResult mergeConfigWithIncludes(
      std::string_view configDir,
      std::span<const std::filesystem::path> baseFiles
  );
  [[nodiscard]] MergeResult mergeConfigWithIncludes(
      std::string_view configDir,
      std::span<const std::filesystem::path> baseFiles,
      std::string_view systemSubdir,
      ArrayMergeRule rule = {}
  );

  struct StagedTomlFile;

  struct SourcedMergeResult {
    MergeResult config;
    ConfigSourceMap sources;
    // Logical paths of discovered documents and include targets, including missing targets.
    std::vector<std::filesystem::path> watchPaths;
  };

  // Same loader, retaining definitions for editing the input documents.
  [[nodiscard]] SourcedMergeResult mergeConfigWithSources(std::string_view configDir);
  [[nodiscard]] SourcedMergeResult
  mergeConfigWithSources(std::string_view configDir, std::span<const StagedTomlFile> staged);
  [[nodiscard]] SourcedMergeResult mergeConfigWithSources(
      std::string_view configDir,
      std::span<const StagedTomlFile> staged,
      std::span<const std::filesystem::path> baseFiles
  );
  // System defaults contribute to the merged config and diagnostics without becoming edit
  // destinations.
  [[nodiscard]] SourcedMergeResult mergeConfigWithSources(
      std::string_view configDir,
      std::span<const StagedTomlFile> staged,
      std::span<const std::filesystem::path> baseFiles,
      std::string_view systemSubdir,
      ArrayMergeRule rule = {}
  );

} // namespace nythera::config
