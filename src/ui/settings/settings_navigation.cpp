#include "ui/settings/settings_navigation.h"

#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/palette.h"
#include "ui/settings/settings_disclosure.h"
#include "ui/style.h"

namespace ui {

  void SettingsNavigationController::setSavedShowAdvanced(bool show) noexcept {
    m_savedShowAdvanced = show;
    if (show) {
      m_temporaryAdvancedReveal = false;
    }
  }

  bool SettingsNavigationController::clearTemporaryReveal() {
    if (!m_temporaryAdvancedReveal) {
      return false;
    }
    m_temporaryAdvancedReveal = false;
    return !m_savedShowAdvanced;
  }

  void SettingsNavigationController::navigateTo(
      const SettingsDestination& dest,
      SettingsDisclosureState* disclosure
  ) {
    m_activeCategoryId = dest.categoryId;
    m_activeSectionId = dest.sectionId;
    m_pendingScrollTargetKey = dest.settingKey;
    m_pendingScrollGroupId = dest.groupId;
    m_temporaryAdvancedReveal = dest.requiresAdvanced && !m_savedShowAdvanced;

    if (disclosure && !dest.groupId.empty()) {
      const std::string scope =
          dest.sectionId.empty() ? dest.categoryId : (dest.categoryId + ":" + dest.sectionId);
      disclosure->setExpanded(scope, dest.groupId, true);
    }
  }

  void SettingsNavigationController::setActiveCategoryAndSection(
      std::string categoryId,
      std::string sectionId
  ) {
    if (categoryId != m_activeCategoryId || sectionId != m_activeSectionId) {
      m_temporaryAdvancedReveal = false;
    }
    m_activeCategoryId = std::move(categoryId);
    m_activeSectionId = std::move(sectionId);
  }

  void SettingsNavigationController::clearPendingScrollTarget() {
    m_pendingScrollTargetKey.clear();
    m_pendingScrollGroupId.clear();
  }

  std::unique_ptr<Flex> makeSettingsRelatedLinksRow(
      std::string_view heading,
      std::span<const SettingsRelatedLink> links,
      // Keep the exported by-value callback signature for existing consumers.
      // NOLINTNEXTLINE(performance-unnecessary-value-param)
      std::function<void(const SettingsDestination&)> onNavigate,
      float scale
  ) {
    auto container = std::make_unique<Flex>();
    container->setDirection(FlexDirection::Vertical);
    container->setAlign(FlexAlign::Stretch);
    container->setGap(Style::spaceXs * scale);
    container->setPadding(Style::spaceXs * scale, 0.0F, 0.0F, 0.0F);

    if (!heading.empty()) {
      auto label = std::make_unique<Label>();
      label->setText(heading);
      label->setFontSize(Style::fontSizeCaption * scale);
      label->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      container->addChild(std::move(label));
    }

    auto wrap = std::make_unique<Flex>();
    wrap->setDirection(FlexDirection::Horizontal);
    wrap->setWrap(true);
    wrap->setAlign(FlexAlign::Center);
    wrap->setGap(Style::spaceSm * scale);

    for (const auto& link : links) {
      auto button = std::make_unique<Button>();
      button->setText(link.label);
      button->useEmbeddedAction("arrow-up-right");
      button->setControlHeight(Style::controlHeightSm * scale);
      button->setFontSize(Style::fontSizeCaption * scale);
      if (onNavigate) {
        button->setOnClick([cb = onNavigate, dest = link.destination] { cb(dest); });
      }
      wrap->addChild(std::move(button));
    }

    container->addChild(std::move(wrap));
    return container;
  }

} // namespace ui
