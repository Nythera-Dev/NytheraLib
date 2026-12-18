#pragma once

#include "ui/palette.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

class Flex;
class Glyph;
class InputArea;
class Label;
class Separator;

namespace ui {

  // Tracks independent multi-group disclosure state per settings scope (e.g. category/section).
  // Supports both default-expanded (collapsed-set, used by Files) and default-first /
  // expand-all-groups (expanded-set, used by Shell) models.
  class SettingsDisclosureState {
  public:
    enum class Mode {
      DefaultExpanded,
      DefaultFirstOrAll,
    };

    explicit SettingsDisclosureState(Mode mode = Mode::DefaultExpanded) : m_mode(mode) {}

    void setMode(Mode mode) noexcept { m_mode = mode; }
    [[nodiscard]] Mode mode() const noexcept { return m_mode; }

    void setExpandAllByDefault(bool expandAll) noexcept { m_expandAllByDefault = expandAll; }
    [[nodiscard]] bool expandAllByDefault() const noexcept { return m_expandAllByDefault; }

    void loadCollapsedKeys(std::unordered_set<std::string> keys);
    [[nodiscard]] const std::unordered_set<std::string>& collapsedKeys() const noexcept {
      return m_collapsedKeys;
    }

    // Seeds a scope on first visit when in DefaultFirstOrAll mode.
    void ensureScopeInitialized(
        std::string_view scopeKey,
        const std::vector<std::string>& groupIds
    );

    [[nodiscard]] bool isExpanded(std::string_view scopeKey, std::string_view groupId) const;
    void setExpanded(std::string_view scopeKey, std::string_view groupId, bool expanded);
    bool toggle(std::string_view scopeKey, std::string_view groupId);
    void expandAll(std::string_view scopeKey, const std::vector<std::string>& groupIds);
    void collapseAll(std::string_view scopeKey);
    void clearScope(std::string_view scopeKey);
    void clearAll();

  private:
    [[nodiscard]] static std::string makeKey(std::string_view scopeKey, std::string_view groupId);

    Mode m_mode = Mode::DefaultExpanded;
    bool m_expandAllByDefault = false;
    std::unordered_set<std::string> m_collapsedKeys;
    std::unordered_map<std::string, std::unordered_set<std::string>> m_expandedByScope;
  };

  struct SettingsCollapsibleCardOptions {
    std::string scopeKey;
    std::string groupId;
    std::string title;
    std::string glyph;
    std::string tabFocusKey;
    float scale = 1.0F;
    float fillOpacity = 0.4F;
    bool expanded = true;
    bool forceExpanded = false;
    bool showSeparator = false;
    std::function<void()> onToggle;
  };

  struct SettingsCollapsibleCard {
    Flex* card = nullptr;
    Flex* header = nullptr;
    Flex* body = nullptr;
    InputArea* headerHitArea = nullptr;
    Glyph* chevron = nullptr;
    Label* titleLabel = nullptr;
    bool expanded = true;

    // Syncs the non-layout header hit area to the laid-out header bounds.
    void syncHeaderHitArea() const;
  };

  [[nodiscard]] SettingsCollapsibleCard addSettingsCollapsibleCard(
      Flex& parent,
      SettingsCollapsibleCardOptions options
  );

} // namespace ui
