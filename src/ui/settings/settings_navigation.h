#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Flex;
class Node;

namespace ui {

  class SettingsDisclosureState;

  struct SettingsDestination {
    std::string categoryId;
    std::string sectionId;
    std::string groupId;
    std::string settingKey;
    bool requiresAdvanced = false;
  };

  struct SettingsRelatedLink {
    std::string label;
    SettingsDestination destination;
  };

  class SettingsNavigationController {
  public:
    void setSavedShowAdvanced(bool show) noexcept;
    [[nodiscard]] bool savedShowAdvanced() const noexcept { return m_savedShowAdvanced; }
    [[nodiscard]] bool temporaryAdvancedReveal() const noexcept {
      return m_temporaryAdvancedReveal;
    }
    [[nodiscard]] bool effectiveShowAdvanced() const noexcept {
      return m_savedShowAdvanced || m_temporaryAdvancedReveal;
    }

    // Clears temporary Advanced reveal (e.g. when user navigates elsewhere or dismisses it).
    // Returns true if the effective filter state changed.
    bool clearTemporaryReveal();

    // Navigates to `dest`, expanding its group in `disclosure` (if provided) and enabling
    // temporary Advanced reveal when `dest.requiresAdvanced && !m_savedShowAdvanced`.
    void navigateTo(
        const SettingsDestination& dest,
        SettingsDisclosureState* disclosure = nullptr
    );

    [[nodiscard]] const std::string& activeCategoryId() const noexcept {
      return m_activeCategoryId;
    }
    [[nodiscard]] const std::string& activeSectionId() const noexcept { return m_activeSectionId; }
    void setActiveCategoryAndSection(std::string categoryId, std::string sectionId = {});

    [[nodiscard]] const std::string& pendingScrollTargetKey() const noexcept {
      return m_pendingScrollTargetKey;
    }
    [[nodiscard]] const std::string& pendingScrollGroupId() const noexcept {
      return m_pendingScrollGroupId;
    }
    void clearPendingScrollTarget();

  private:
    std::string m_activeCategoryId;
    std::string m_activeSectionId;
    std::string m_pendingScrollTargetKey;
    std::string m_pendingScrollGroupId;
    bool m_savedShowAdvanced = false;
    bool m_temporaryAdvancedReveal = false;
  };

  [[nodiscard]] std::unique_ptr<Flex> makeSettingsRelatedLinksRow(
      std::string_view heading,
      std::span<const SettingsRelatedLink> links,
      std::function<void(const SettingsDestination&)> onNavigate,
      float scale = 1.0F
  );

} // namespace ui
