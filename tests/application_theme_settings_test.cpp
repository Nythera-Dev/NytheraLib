#include "render/core/color.h"
#include "render/core/color_role.h"
#include "render/scene/input_area.h"
#include "render/scene/node.h"
#include "test_check.h"
#include "ui/controls/flex.h"
#include "ui/controls/select.h"
#include "ui/settings/application_theme_settings.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>

namespace {

  std::string focusKeyForSelect(const Select& select) {
    for (const auto& child : select.children()) {
      if (const auto* area = dynamic_cast<const InputArea*>(child.get())) {
        return std::string(area->tabFocusKey());
      }
    }
    return {};
  }

  void collectSelects(Node& root, std::map<std::string, Select*>& out) {
    if (auto* select = dynamic_cast<Select*>(&root)) {
      const std::string key = focusKeyForSelect(*select);
      if (key.starts_with("palette-colour:theme:colors:")) {
        out.emplace(key.substr(std::string_view("palette-colour:theme:colors:").size()), select);
      }
      return;
    }
    for (const auto& child : root.children()) {
      collectSelects(*child, out);
    }
  }

  void testInheritedSelectionsAndReselectGuard() {
    Flex body;
    int changeCalls = 0;
    ui::ApplicationThemeSettingsProps props;
    props.onColorOverrideChanged = [&](ColorRole, const Color&) { ++changeCalls; };

    ui::addApplicationThemeColorOverrideRows(body, props);

    std::map<std::string, Select*> selects;
    collectSelects(body, selects);
    TEST_CHECK(selects.size() == std::size(kColorRoleTokens));

    for (std::size_t i = 0; i < std::size(kColorRoleTokens); ++i) {
      const auto& [role, token] = kColorRoleTokens[i];
      const auto it = selects.find(std::string(token));
      TEST_CHECK(it != selects.end());
      TEST_CHECK(it->second->selectedIndex() == i);
      TEST_CHECK(it->second->selectedText() == token);
    }

    // Re-selecting the currently displayed inherited role must not persist an override.
    selects.at("secondary")->setSelectedIndex(selects.at("secondary")->selectedIndex());
    TEST_CHECK(changeCalls == 0);
  }

  void testOverriddenRoleSelectsFixedEntry() {
    Flex body;
    ui::ApplicationThemeSettingsProps props;
    props.overrides.colorOverrides.emplace(ColorRole::Secondary, rgbHex(0x11AA55));

    ui::addApplicationThemeColorOverrideRows(body, props);

    std::map<std::string, Select*> selects;
    collectSelects(body, selects);
    TEST_CHECK(selects.size() == std::size(kColorRoleTokens));

    for (std::size_t i = 0; i < std::size(kColorRoleTokens); ++i) {
      const auto& [role, token] = kColorRoleTokens[i];
      const auto it = selects.find(std::string(token));
      TEST_CHECK(it != selects.end());
      if (role == ColorRole::Secondary) {
        TEST_CHECK(it->second->selectedIndex() == std::size(kColorRoleTokens));
        TEST_CHECK(it->second->selectedText() == "#11AA55");
      } else {
        TEST_CHECK(it->second->selectedIndex() == i);
        TEST_CHECK(it->second->selectedText() == token);
      }
    }
  }

} // namespace

int main() {
  testInheritedSelectionsAndReselectGuard();
  testOverriddenRoleSelectsFixedEntry();
  return 0;
}
