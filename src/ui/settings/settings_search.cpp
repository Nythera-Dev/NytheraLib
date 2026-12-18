#include "ui/settings/settings_search.h"

#include <algorithm>
#include <glib.h>
#include <memory>

namespace ui {

  std::string normalizeSettingsSearchText(std::string_view text) {
    if (text.empty()) {
      return {};
    }
    using OwnedString = std::unique_ptr<gchar, decltype(&g_free)>;
    const OwnedString valid(
        g_utf8_make_valid(text.data(), static_cast<gssize>(text.size())),
        &g_free
    );
    if (!valid) {
      return {};
    }
    const OwnedString normalized(g_utf8_normalize(valid.get(), -1, G_NORMALIZE_DEFAULT), &g_free);
    const char* source = normalized ? normalized.get() : valid.get();
    const OwnedString folded(g_utf8_casefold(source, -1), &g_free);
    return folded ? std::string(folded.get()) : std::string{};
  }

  bool matchesNormalizedSettingsQuery(
      const SettingsSearchEntry& entry,
      std::string_view normalizedQuery,
      int* scoreOut
  ) {
    if (normalizedQuery.empty()) {
      if (scoreOut) {
        *scoreOut = 0;
      }
      return true;
    }
    int score = 0;
    const auto check = [&](std::string_view field, int weight) {
      if (field.empty()) {
        return;
      }
      const std::string normalized = normalizeSettingsSearchText(field);
      const std::size_t pos = normalized.find(normalizedQuery);
      if (pos != std::string::npos) {
        score = std::max(score, weight + (pos == 0 ? 15 : 0));
      }
    };

    check(entry.title, 100);
    check(entry.subtitle, 70);
    check(entry.keywords, 60);
    check(entry.groupLabel, 50);
    check(entry.sectionLabel, 40);
    check(entry.categoryLabel, 35);
    check(entry.settingKey, 25);

    if (scoreOut) {
      *scoreOut = score;
    }
    return score > 0;
  }

  std::vector<SettingsSearchResult> SettingsSearchIndex::search(
      std::string_view query,
      const SettingsSearchOptions& options
  ) const {
    const std::string normalizedQuery = normalizeSettingsSearchText(query);
    std::vector<SettingsSearchResult> results;
    for (const auto& entry : m_entries) {
      if (!options.showAdvanced && entry.advanced) {
        continue;
      }
      if (options.modifiedOnly && !entry.modified) {
        continue;
      }
      int score = 0;
      if (!matchesNormalizedSettingsQuery(entry, normalizedQuery, &score)) {
        continue;
      }
      results.push_back({.entry = &entry, .score = score});
    }
    std::ranges::stable_sort(results, [](const SettingsSearchResult& a, const SettingsSearchResult& b) {
      return a.score > b.score;
    });
    if (options.maxResults > 0 && results.size() > options.maxResults) {
      results.resize(options.maxResults);
    }
    return results;
  }

} // namespace ui
