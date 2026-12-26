#include "ui/settings/settings_disclosure.h"

#include "cursor-shape-v1-client-protocol.h"
#include "render/scene/input_area.h"
#include "ui/builders.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/label.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/typography.h"

#include <linux/input-event-codes.h>

namespace ui {

  std::string
  SettingsDisclosureState::makeKey(std::string_view scopeKey, std::string_view groupId) {
    if (scopeKey.empty()) {
      return std::string(groupId);
    }
    std::string result;
    result.reserve(scopeKey.size() + 1 + groupId.size());
    result.append(scopeKey);
    result.push_back(':');
    result.append(groupId);
    return result;
  }

  void SettingsDisclosureState::loadCollapsedKeys(std::unordered_set<std::string> keys) {
    m_collapsedKeys = std::move(keys);
  }

  void SettingsDisclosureState::ensureScopeInitialized(
      std::string_view scopeKey,
      const std::vector<std::string>& groupIds
  ) {
    if (m_mode != Mode::DefaultFirstOrAll || groupIds.empty()) {
      return;
    }
    const std::string scope(scopeKey);
    if (m_expandedByScope.contains(scope)) {
      return;
    }
    auto& set = m_expandedByScope[scope];
    if (m_expandAllByDefault) {
      for (const auto& id : groupIds) {
        set.insert(id);
      }
    } else {
      set.insert(groupIds.front());
    }
  }

  bool
  SettingsDisclosureState::isExpanded(std::string_view scopeKey, std::string_view groupId) const {
    if (m_mode == Mode::DefaultExpanded) {
      return !m_collapsedKeys.contains(makeKey(scopeKey, groupId));
    }
    const auto it = m_expandedByScope.find(std::string(scopeKey));
    if (it == m_expandedByScope.end()) {
      return m_expandAllByDefault;
    }
    return it->second.contains(std::string(groupId));
  }

  void SettingsDisclosureState::setExpanded(
      std::string_view scopeKey,
      std::string_view groupId,
      bool expanded
  ) {
    if (m_mode == Mode::DefaultExpanded) {
      const std::string key = makeKey(scopeKey, groupId);
      if (expanded) {
        m_collapsedKeys.erase(key);
      } else {
        m_collapsedKeys.insert(key);
      }
      return;
    }
    auto& set = m_expandedByScope[std::string(scopeKey)];
    if (expanded) {
      set.insert(std::string(groupId));
    } else {
      set.erase(std::string(groupId));
    }
  }

  bool SettingsDisclosureState::toggle(std::string_view scopeKey, std::string_view groupId) {
    const bool next = !isExpanded(scopeKey, groupId);
    setExpanded(scopeKey, groupId, next);
    return next;
  }

  void SettingsDisclosureState::expandAll(
      std::string_view scopeKey,
      const std::vector<std::string>& groupIds
  ) {
    if (m_mode == Mode::DefaultExpanded) {
      for (const auto& id : groupIds) {
        m_collapsedKeys.erase(makeKey(scopeKey, id));
      }
      return;
    }
    auto& set = m_expandedByScope[std::string(scopeKey)];
    for (const auto& id : groupIds) {
      set.insert(id);
    }
  }

  void SettingsDisclosureState::collapseAll(std::string_view scopeKey) {
    if (m_mode == Mode::DefaultFirstOrAll) {
      m_expandedByScope[std::string(scopeKey)].clear();
    }
  }

  void SettingsDisclosureState::clearScope(std::string_view scopeKey) {
    m_expandedByScope.erase(std::string(scopeKey));
  }

  void SettingsDisclosureState::clearAll() {
    m_collapsedKeys.clear();
    m_expandedByScope.clear();
  }

  void SettingsCollapsibleCard::syncHeaderHitArea() const {
    if (header && headerHitArea) {
      headerHitArea->setPosition(0.0F, 0.0F);
      headerHitArea->setSize(header->width(), header->height());
    }
  }

  SettingsCollapsibleCard
  addSettingsCollapsibleCard(Flex& parent, SettingsCollapsibleCardOptions options) {
    SettingsCollapsibleCard result;
    const float scale = options.scale;
    const bool effectiveExpanded = options.forceExpanded || options.expanded;
    result.expanded = effectiveExpanded;

    auto hitArea = std::make_unique<InputArea>();
    hitArea->setParticipatesInLayout(false);
    hitArea->setAcceptedButtons(InputArea::buttonMask(BTN_LEFT));
    hitArea->setCursorShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER);
    hitArea->setPropagateEvents(false);
    hitArea->setFocusable(true);
    if (!options.tabFocusKey.empty()) {
      hitArea->setTabFocusKey(options.tabFocusKey);
    }
    if (options.onToggle) {
      hitArea->setOnClick([cb = std::move(options.onToggle)](const InputArea::PointerData& d) {
        if (d.button == BTN_LEFT) {
          cb();
        }
      });
    }
    result.headerHitArea = hitArea.get();

    auto card = std::make_unique<Flex>();
    card->setDirection(FlexDirection::Vertical);
    card->setAlign(FlexAlign::Stretch);
    card->setGap(Style::spaceSm * scale);
    card->setCardStyle(scale, options.fillOpacity);

    auto header = std::make_unique<Flex>();
    header->setDirection(FlexDirection::Horizontal);
    header->setAlign(FlexAlign::Center);
    header->setGap(Style::spaceSm * scale);
    header->addChild(std::move(hitArea));

    if (!options.glyph.empty()) {
      auto icon = std::make_unique<Glyph>();
      icon->setGlyph(options.glyph);
      icon->setGlyphSize(Style::fontSizeTitle * scale);
      icon->setColor(colorSpecFromRole(ColorRole::Primary));
      header->addChild(std::move(icon));
    }

    auto title = std::make_unique<Label>();
    title->setText(options.title);
    applyTypography(*title, TypographyRole::SectionHeading, scale);
    title->setColor(colorSpecFromRole(ColorRole::Primary));
    title->setFlexGrow(1.0F);
    result.titleLabel = static_cast<Label*>(header->addChild(std::move(title)));

    auto chevron = std::make_unique<Glyph>();
    chevron->setGlyph(effectiveExpanded ? "chevron-down" : "chevron-right");
    chevron->setGlyphSize(16.0F * scale);
    chevron->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
    result.chevron = static_cast<Glyph*>(header->addChild(std::move(chevron)));

    result.header = static_cast<Flex*>(card->addChild(std::move(header)));

    if (options.showSeparator && effectiveExpanded) {
      constexpr float kDisclosureSeparatorOpacity = 0.45F;
      auto sep = std::make_unique<Separator>();
      sep->setColor(colorSpecFromRole(ColorRole::OutlineVariant, kDisclosureSeparatorOpacity));
      card->addChild(std::move(sep));
    }

    auto body = std::make_unique<Flex>();
    body->setDirection(FlexDirection::Vertical);
    body->setAlign(FlexAlign::Stretch);
    body->setGap(Style::spaceSm * scale);
    body->setVisible(effectiveExpanded);
    body->setParticipatesInLayout(effectiveExpanded);
    body->setExcludeSubtreeFromTabOrder(!effectiveExpanded);
    result.body = static_cast<Flex*>(card->addChild(std::move(body)));

    result.card = static_cast<Flex*>(parent.addChild(std::move(card)));
    return result;
  }

} // namespace ui
