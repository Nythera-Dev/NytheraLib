#include "config/config_sources.h"

#include <algorithm>

namespace nythera::config {

  std::span<const ConfigDefinition> ConfigSourceMap::definitions(const ConfigKeyPath& path) const {
    const auto entry = m_entries.find(path);
    if (entry == m_entries.end()) {
      return {};
    }
    return entry->second.definitions;
  }

  const ConfigDefinition* ConfigSourceMap::winner(const ConfigKeyPath& path) const {
    const auto entry = m_entries.find(path);
    if (entry == m_entries.end() || !entry->second.winner) {
      return nullptr;
    }
    return &entry->second.definitions[*entry->second.winner];
  }

  void ConfigSourceMap::record(
      const std::filesystem::path& file,
      const toml::table& document,
      ArrayMergeRule rule
  ) {
    ConfigSourceMap source;
    const std::string filename = std::filesystem::absolute(file).string();
    ConfigKeyPath path;
    for (const auto& [key, node] : document) {
      if (key != "include") {
        path.assign(1, std::string(key.str()));
        source.recordNode(path, node, filename);
      }
    }
    overlay(source, rule);
  }

  void ConfigSourceMap::recordNode(
      ConfigKeyPath& path,
      const toml::node& node,
      const std::string& file
  ) {
    const auto& position = node.source().begin;
    const auto* table = node.as_table();
    const auto kind = table != nullptr ? ConfigDefinitionKind::Table
        : node.is_array()              ? ConfigDefinitionKind::Array
                                       : ConfigDefinitionKind::Value;
    m_entries.emplace(
        path,
        Entry{{ConfigDefinition{{file, position.line, position.column}, kind}}, 0}
    );
    if (table != nullptr) {
      for (const auto& [key, child] : *table) {
        path.emplace_back(key.str());
        recordNode(path, child, file);
        path.pop_back();
      }
    }
  }

  void ConfigSourceMap::overlay(const ConfigSourceMap& source, ArrayMergeRule rule) {
    const ConfigKeyPath* ignoredArray = nullptr;
    std::vector<const ConfigKeyPath*> mergedTables;
    for (const auto& [path, incoming] : source.m_entries) {
      auto& entry = m_entries[path];
      const std::size_t offset = entry.definitions.size();
      entry.definitions.append_range(incoming.definitions);
      if (ignoredArray && !std::ranges::starts_with(path, *ignoredArray)) {
        ignoredArray = nullptr;
      }
      while (!mergedTables.empty() && !std::ranges::starts_with(path, *mergedTables.back())) {
        mergedTables.pop_back();
      }
      if (!incoming.winner || ignoredArray) {
        continue;
      }

      const auto kind = incoming.definitions[*incoming.winner].kind;
      // Match the array rule used when merging two existing tables.
      if (!mergedTables.empty()
          && path.size() == mergedTables.back()->size() + 1
          && path.back() == rule.array
          && kind != ConfigDefinitionKind::Array) {
        ignoredArray = &path;
        continue;
      }
      if (!rule.table.empty()
          && path.back() == rule.table
          && kind == ConfigDefinitionKind::Table
          && entry.winner
          && entry.definitions[*entry.winner].kind == ConfigDefinitionKind::Table) {
        mergedTables.push_back(&path);
      }

      entry.winner = offset + *incoming.winner;
      if (kind != ConfigDefinitionKind::Table) {
        // A scalar or array replaces a whole table. Keep its old definitions
        // for reset/deletion, while removing their status as effective sources.
        for (auto child = m_entries.upper_bound(path);
             child != m_entries.end() && std::ranges::starts_with(child->first, path);
             ++child) {
          child->second.winner.reset();
        }
      }
    }
  }

} // namespace nythera::config
