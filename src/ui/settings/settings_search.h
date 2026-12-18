#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ui {

  struct SettingsSearchEntry {
    std::string categoryId;
    std::string categoryLabel;
    std::string sectionId;
    std::string sectionLabel;
    std::string groupId;
    std::string groupLabel;
    std::string settingKey;
    std::string title;
    std::string subtitle;
    std::string keywords;
    bool advanced = false;
    bool modified = false;
  };

  struct SettingsSearchOptions {
    bool showAdvanced = true;
    bool modifiedOnly = false;
    std::size_t maxResults = 50;
  };

  struct SettingsSearchResult {
    const SettingsSearchEntry* entry = nullptr;
    int score = 0;
  };

  [[nodiscard]] std::string normalizeSettingsSearchText(std::string_view text);

  [[nodiscard]] bool matchesNormalizedSettingsQuery(
      const SettingsSearchEntry& entry,
      std::string_view normalizedQuery,
      int* scoreOut = nullptr
  );

  class SettingsSearchIndex {
  public:
    void clear() { m_entries.clear(); }
    void setEntries(std::vector<SettingsSearchEntry> entries) { m_entries = std::move(entries); }
    void addEntry(SettingsSearchEntry entry) { m_entries.push_back(std::move(entry)); }

    [[nodiscard]] const std::vector<SettingsSearchEntry>& entries() const noexcept {
      return m_entries;
    }

    [[nodiscard]] std::vector<SettingsSearchResult> search(
        std::string_view query,
        const SettingsSearchOptions& options = {}
    ) const;

  private:
    std::vector<SettingsSearchEntry> m_entries;
  };

} // namespace ui
