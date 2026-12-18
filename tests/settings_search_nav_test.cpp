#include "test_check.h"
#include "ui/controls/flex.h"
#include "ui/settings/settings_disclosure.h"
#include "ui/settings/settings_navigation.h"
#include "ui/settings/settings_search.h"

#include <vector>

int main() {
  ui::SettingsSearchIndex index;
  index.setEntries({
      {
          .categoryId = "appearance",
          .categoryLabel = "Appearance",
          .sectionId = "transparency",
          .sectionLabel = "Transparency",
          .groupId = "window-opacity",
          .groupLabel = "Window Opacity",
          .settingKey = "appearance.transparency",
          .title = "Panel opacity",
          .subtitle = "Adjust background opacity",
          .keywords = "alpha blur",
          .advanced = false,
          .modified = true,
      },
      {
          .categoryId = "authentication",
          .categoryLabel = "Authentication",
          .sectionId = "polkit",
          .sectionLabel = "Polkit",
          .groupId = "agent",
          .groupLabel = "Polkit Agent",
          .settingKey = "auth.polkit_timeout",
          .title = "Authentication timeout",
          .subtitle = "Seconds before cancelling",
          .advanced = true,
          .modified = false,
      },
  });

  // Non-advanced search excludes advanced entry.
  const auto basic = index.search("timeout", {.showAdvanced = false});
  TEST_CHECK(basic.empty());

  // Advanced search finds it.
  const auto adv = index.search("TIMEOUT", {.showAdvanced = true});
  TEST_CHECK(adv.size() == 1 && adv.front().entry->settingKey == "auth.polkit_timeout");

  // Modified-only filter finds modified entry.
  const auto mod = index.search("opacity", {.showAdvanced = false, .modifiedOnly = true});
  TEST_CHECK(mod.size() == 1 && mod.front().entry->settingKey == "appearance.transparency");

  // Navigation controller: temporary Advanced reveal without mutating savedShowAdvanced.
  ui::SettingsDisclosureState disclosure(ui::SettingsDisclosureState::Mode::DefaultFirstOrAll);
  disclosure.ensureScopeInitialized("authentication:polkit", {"other", "agent"});
  TEST_CHECK(!disclosure.isExpanded("authentication:polkit", "agent"));

  ui::SettingsNavigationController nav;
  nav.setSavedShowAdvanced(false);
  nav.navigateTo(
      {
          .categoryId = "authentication",
          .sectionId = "polkit",
          .groupId = "agent",
          .settingKey = "auth.polkit_timeout",
          .requiresAdvanced = true,
      },
      &disclosure
  );
  TEST_CHECK(nav.activeCategoryId() == "authentication");
  TEST_CHECK(nav.activeSectionId() == "polkit");
  TEST_CHECK(disclosure.isExpanded("authentication:polkit", "agent"));
  TEST_CHECK(nav.temporaryAdvancedReveal());
  TEST_CHECK(nav.effectiveShowAdvanced());
  TEST_CHECK(!nav.savedShowAdvanced());

  // Navigating away restores saved filter state.
  nav.setActiveCategoryAndSection("appearance", "theme");
  TEST_CHECK(!nav.temporaryAdvancedReveal());
  TEST_CHECK(!nav.effectiveShowAdvanced());

  // Related links row builds clickable actions.
  ui::SettingsDestination clicked;
  std::vector<ui::SettingsRelatedLink> links = {
      {.label = "Bars -> Effects", .destination = {.categoryId = "bars", .sectionId = "effects"}},
      {.label = "Dock -> Effects", .destination = {.categoryId = "dock", .sectionId = "effects"}},
  };
  auto row = ui::makeSettingsRelatedLinksRow(
      "Related settings",
      links,
      [&](const ui::SettingsDestination& dest) { clicked = dest; }
  );
  TEST_CHECK(row != nullptr);
  TEST_CHECK(row->children().size() == 2);

  return 0;
}
