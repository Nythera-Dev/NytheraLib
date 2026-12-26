#include "ui/settings/settings_frame.h"

#include "render/scene/input_area.h"
#include "ui/builders.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/controls/roving_list_nav.h"
#include "ui/controls/scroll_view.h"
#include "ui/controls/segmented.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/scroll_into_view.h"
#include "ui/settings_layout.h"
#include "ui/style.h"
#include "ui/typography.h"
#include "ui/views/sidebar_pane.h"

#include <algorithm>

namespace ui {

  std::unique_ptr<Flex> SettingsFrame::build(SettingsFrameOptions options) {
    m_scale = std::max(0.5F, options.scale);
    m_contentScrollState = options.contentScrollState;
    m_minSidebarWidth = std::max(140.0F, options.minSidebarWidth);
    m_maxSidebarWidth = std::max(m_minSidebarWidth, options.maxSidebarWidth);
    m_sidebarWidth = std::clamp(options.sidebarWidth, m_minSidebarWidth, m_maxSidebarWidth);
    m_resizableSidebar = options.resizableSidebar;

    auto root = std::make_unique<Flex>();
    root->setDirection(FlexDirection::Horizontal);
    root->setAlign(FlexAlign::Stretch);
    root->setGap(0.0F);
    m_root = root.get();

    if (options.showSidebar) {
      auto sidebar = std::make_unique<Flex>();
      sidebar->setDirection(FlexDirection::Vertical);
      sidebar->setAlign(FlexAlign::Stretch);
      sidebar->setMinWidth(m_sidebarWidth * m_scale);
      sidebar->setMaxWidth(m_sidebarWidth * m_scale);
      sidebar->setPadding(Style::spaceMd * m_scale);
      sidebar->setGap(Style::spaceSm * m_scale);
      m_sidebar = static_cast<Flex*>(root->addChild(std::move(sidebar)));

      if (!options.sidebarTitle.empty()) {
        auto title = std::make_unique<Label>();
        title->setText(options.sidebarTitle);
        applyTypography(*title, TypographyRole::SectionHeading, m_scale);
        title->setColor(colorSpecFromRole(ColorRole::OnSurface));
        title->setHitTestVisible(false);
        m_sidebar->addChild(std::move(title));
      }

      if (options.showSearch) {
        auto search = std::make_unique<Input>();
        search->setPlaceholder(options.searchPlaceholder);
        search->setValue(options.searchQuery);
        search->setControlHeight(Style::controlHeightSm * m_scale);
        search->setClearButtonEnabled(true);
        if (search->inputArea()) {
          search->inputArea()->setTabFocusKey("settings-search");
        }
        if (options.onSearchChanged) {
          search->setOnChange([cb = options.onSearchChanged](const std::string& text) {
            cb(text);
          });
        }
        m_searchInput = static_cast<Input*>(m_sidebar->addChild(std::move(search)));
      } else {
        m_searchInput = nullptr;
      }

      auto sidebarScroll = std::make_unique<ScrollView>();
      sidebarScroll->setFlexGrow(1.0F);
      sidebarScroll->setContentScale(m_scale);
      sidebarScroll->setViewportPaddingH(0.0F);
      sidebarScroll->setViewportPaddingV(0.0F);
      if (options.sidebarScrollState) {
        sidebarScroll->bindState(options.sidebarScrollState);
      }
      auto* scrollPtr = static_cast<ScrollView*>(m_sidebar->addChild(std::move(sidebarScroll)));

      auto navHost = std::make_unique<RovingListNavHost>(RovingListNavController::Options{
          .axis = RovingListNavAxis::Vertical,
          .mode = RovingListNavMode::FollowFocus,
          .keepItemsInTabOrder = false,
          .scrollIntoView = [scrollPtr](const Node* node) {
            if (scrollPtr && node) {
              scrollNodeIntoScrollView(*scrollPtr, nullptr, *node, 8.0F);
            }
          },
      });
      navHost->setDirection(FlexDirection::Vertical);
      navHost->setAlign(FlexAlign::Stretch);
      navHost->setGap(Style::spaceXs * m_scale);
      navHost->setTabFocusKey("settings-categories");
      m_sidebarNav =
          static_cast<RovingListNavHost*>(scrollPtr->content()->addChild(std::move(navHost)));

      auto footer = std::make_unique<Flex>();
      footer->setDirection(FlexDirection::Vertical);
      footer->setAlign(FlexAlign::Stretch);
      footer->setGap(Style::spaceXs * m_scale);
      footer->setVisible(false);
      footer->setParticipatesInLayout(false);
      m_sidebarFooter = static_cast<Flex*>(m_sidebar->addChild(std::move(footer)));

      if (m_resizableSidebar) {
        m_sidebarDivider = PaneDivider({
            .trailing = false,
            .width = kPaneDividerWidth * m_scale,
            .idleOpacity = 0.45F,
            .clampWidth =
                [this](float proposed) {
                  float upper = m_maxSidebarWidth;
                  if (m_root && m_root->width() > 0.0F) {
                    upper = std::min(
                        upper,
                        std::max(m_minSidebarWidth, m_root->width() / m_scale - 340.0F)
                    );
                  }
                  return std::clamp(proposed, m_minSidebarWidth, upper);
                },
            .onWidthChanged =
                [this, onChanged = options.onSidebarWidthChanged](float w) {
                  setSidebarWidth(w);
                  if (onChanged) {
                    onChanged(w);
                  }
                },
            .onCommitWidth =
                [this, onCommitted = options.onSidebarWidthCommitted](float w) {
                  setSidebarWidth(w);
                  if (onCommitted) {
                    onCommitted(w);
                  }
                },
            .onSetCursor = options.onSetCursorShape,
            .onCancelPointerCapture = options.onCancelPointerCapture,
            .onPointerLeave = options.onPointerLeave,
            .onRequestLayout = options.onRequestLayout,
            .onRequestRedraw = options.onRequestRedraw,
        });
        root->addChild(m_sidebarDivider.buildNode());
      } else {
        constexpr float kSidebarDividerOpacity = 0.45F;
        m_sidebarDivider.detachNode();
        auto sep = std::make_unique<Separator>();
        sep->setOrientation(SeparatorOrientation::VerticalRule);
        sep->setColor(colorSpecFromRole(ColorRole::OutlineVariant, kSidebarDividerOpacity));
        root->addChild(std::move(sep));
      }
    } else {
      m_sidebar = nullptr;
      m_sidebarDivider.detachNode();
      m_searchInput = nullptr;
      m_sidebarNav = nullptr;
      m_sidebarFooter = nullptr;
    }

    auto contentCol = std::make_unique<Flex>();
    contentCol->setDirection(FlexDirection::Vertical);
    contentCol->setAlign(FlexAlign::Stretch);
    contentCol->setFlexGrow(1.0F);
    contentCol->setPadding(Style::spaceLg * m_scale);
    contentCol->setGap(Style::spaceMd * m_scale);
    m_contentColumn = static_cast<Flex*>(root->addChild(std::move(contentCol)));

    auto headerRow = std::make_unique<Flex>();
    headerRow->setDirection(FlexDirection::Horizontal);
    headerRow->setAlign(FlexAlign::Center);
    headerRow->setGap(Style::spaceSm * m_scale);
    m_headerRow = static_cast<Flex*>(m_contentColumn->addChild(std::move(headerRow)));

    auto headerGlyph = std::make_unique<Glyph>();
    headerGlyph->setGlyph(options.headerGlyph);
    headerGlyph->setGlyphSize(20.0F * m_scale);
    headerGlyph->setColor(colorSpecFromRole(ColorRole::Primary));
    headerGlyph->setVisible(!options.headerGlyph.empty());
    headerGlyph->setParticipatesInLayout(!options.headerGlyph.empty());
    headerGlyph->setHitTestVisible(false);
    m_headerGlyph = static_cast<Glyph*>(m_headerRow->addChild(std::move(headerGlyph)));

    auto headerTitle = std::make_unique<Label>();
    headerTitle->setText(options.headerTitle);
    applyTypography(*headerTitle, TypographyRole::PageHeading, m_scale);
    headerTitle->setColor(colorSpecFromRole(ColorRole::OnSurface));
    headerTitle->setFlexGrow(1.0F);
    headerTitle->setHitTestVisible(false);
    m_headerTitle = static_cast<Label*>(m_headerRow->addChild(std::move(headerTitle)));

    auto headerActions = std::make_unique<Flex>();
    headerActions->setDirection(FlexDirection::Horizontal);
    headerActions->setAlign(FlexAlign::Center);
    headerActions->setGap(Style::spaceSm * m_scale);
    m_headerActions = static_cast<Flex*>(m_headerRow->addChild(std::move(headerActions)));

    if (options.showCloseButton) {
      auto close = std::make_unique<Button>();
      close->setVariant(ButtonVariant::Ghost);
      close->setGlyph("x");
      close->setGlyphSize(16.0F * m_scale);
      close->setControlHeight(Style::controlHeightSm * m_scale);
      close->setPadding(0.0F, 6.0F * m_scale);
      close->useForegroundHover();
      close->setTooltip("Close");
      if (options.onClose) {
        close->setOnClick(std::move(options.onClose));
      }
      m_closeButton = static_cast<Button*>(m_headerRow->addChild(std::move(close)));
    } else {
      m_closeButton = nullptr;
    }

    if (!options.subtitle.empty()) {
      auto sub = std::make_unique<Label>();
      sub->setText(options.subtitle);
      sub->setFontSize(Style::fontSizeCaption * m_scale);
      sub->setColor(colorSpecFromRole(ColorRole::OnSurfaceVariant));
      m_subtitleLabel = static_cast<Label*>(m_contentColumn->addChild(std::move(sub)));
    } else {
      m_subtitleLabel = nullptr;
    }

    auto sectionBar = std::make_unique<Flex>();
    sectionBar->setDirection(FlexDirection::Horizontal);
    sectionBar->setAlign(FlexAlign::Center);
    sectionBar->setVisible(false);
    sectionBar->setParticipatesInLayout(false);
    m_sectionBar = static_cast<Flex*>(m_contentColumn->addChild(std::move(sectionBar)));
    m_sectionSelector = nullptr;

    auto statusBanner = makeSettingsStatusBanner({
        .message = "",
        .error = false,
        .scale = m_scale,
        .messageOut = &m_statusLabel,
    });
    statusBanner->setVisible(false);
    statusBanner->setParticipatesInLayout(false);
    m_statusBanner = static_cast<Flex*>(m_contentColumn->addChild(std::move(statusBanner)));

    auto revealBanner = makeSettingsStatusBanner({
        .message = options.temporaryRevealMessage,
        .error = false,
        .scale = m_scale,
        .onDismiss = std::move(options.onDismissTemporaryReveal),
        .messageOut = &m_revealLabel,
    });
    revealBanner->setVisible(options.temporaryAdvancedReveal);
    revealBanner->setParticipatesInLayout(options.temporaryAdvancedReveal);
    m_revealBanner = static_cast<Flex*>(m_contentColumn->addChild(std::move(revealBanner)));

    auto contentScroll = std::make_unique<ScrollView>();
    contentScroll->setFlexGrow(1.0F);
    contentScroll->setContentScale(m_scale);
    contentScroll->setViewportPaddingH(0.0F);
    contentScroll->setViewportPaddingV(0.0F);
    if (options.contentScrollState) {
      contentScroll->bindState(options.contentScrollState);
    }
    m_contentScroll = static_cast<ScrollView*>(m_contentColumn->addChild(std::move(contentScroll)));
    m_contentBody = m_contentScroll->content();
    m_contentBody->setDirection(FlexDirection::Vertical);
    m_contentBody->setAlign(FlexAlign::Stretch);
    m_contentBody->setGap(Style::spaceMd * m_scale);

    auto emptyHost = std::make_unique<Flex>();
    emptyHost->setDirection(FlexDirection::Vertical);
    emptyHost->setAlign(FlexAlign::Center);
    emptyHost->setJustify(FlexJustify::Center);
    emptyHost->setFlexGrow(1.0F);
    emptyHost->setVisible(false);
    emptyHost->setParticipatesInLayout(false);
    m_emptyHost = static_cast<Flex*>(m_contentColumn->addChild(std::move(emptyHost)));

    return root;
  }

  void SettingsFrame::addNavItemTo(Flex& parent, const SettingsSidebarItem& item) {
    auto btn = makeSidebarNavRow({
        .label = item.label,
        .icon = item.glyph,
        .tabFocusKey = item.tabFocusKey,
        .selected = item.selected,
        .accentOnlySelection = true,
        .muted = item.muted,
        .submenu = item.indented,
        .scale = m_scale,
        .onClick = item.onSelect,
        .onRightClick = item.onRightClick,
    });
    if (item.indented) {
      btn->setPadding(0.0F, Style::spaceSm * m_scale, 0.0F, (Style::spaceMd + 8.0F) * m_scale);
    }
    Button* ptr = btn.get();
    if (m_sidebarNav) {
      m_sidebarNav->registerItem(ptr, item.onSelect);
    }
    parent.addChild(std::move(btn));
    if (item.afterItem) {
      item.afterItem(parent);
    }
  }

  void SettingsFrame::setSidebarItems(const std::vector<SettingsSidebarItem>& items) {
    if (!m_sidebarNav) {
      return;
    }
    m_sidebarNav->clearItems();
    while (!m_sidebarNav->children().empty()) {
      m_sidebarNav->removeChild(m_sidebarNav->children().back().get());
    }
    for (const auto& item : items) {
      addNavItemTo(*m_sidebarNav, item);
    }
  }

  void SettingsFrame::setSidebarGroups(const std::vector<SettingsSidebarGroup>& groups) {
    if (!m_sidebarNav) {
      return;
    }
    m_sidebarNav->clearItems();
    while (!m_sidebarNav->children().empty()) {
      m_sidebarNav->removeChild(m_sidebarNav->children().back().get());
    }
    m_sidebarNav->setGap(kSidebarGroupGap * m_scale);
    for (const auto& group : groups) {
      auto section = makeSidebarSection({
          .title = group.title,
          .expanded = group.expanded,
          .subsection = false,
          .scale = m_scale,
          .rowIndent = kSidebarSubmenuIndent,
          .rowGap = 2.0F,
          .tabFocusKey = "settings-group:" + group.id,
          .onToggle = group.onToggle,
      });
      for (const auto& item : group.items) {
        auto btn = makeSidebarNavRow({
            .label = item.label,
            .icon = item.glyph,
            .tabFocusKey = item.tabFocusKey,
            .selected = item.selected,
            .accentOnlySelection = true,
            .muted = item.muted,
            .submenu = true,
            .scale = m_scale,
            .onClick = item.onSelect,
            .onRightClick = item.onRightClick,
        });
        Button* ptr = btn.get();
        m_sidebarNav->registerItem(ptr, item.onSelect);
        if (item.indented) {
          auto nested = std::make_unique<Flex>();
          nested->setDirection(FlexDirection::Vertical);
          nested->setAlign(FlexAlign::Stretch);
          nested->setPadding(0.0F, 0.0F, 0.0F, kSidebarSubmenuIndent * m_scale);
          Flex* nestedPtr = nested.get();
          nested->addChild(std::move(btn));
          if (item.afterItem) {
            item.afterItem(*nestedPtr);
          }
          section.body->addChild(std::move(nested));
        } else {
          section.body->addChild(std::move(btn));
          if (item.afterItem) {
            item.afterItem(*section.body);
          }
        }
      }
      m_sidebarNav->addChild(std::move(section.root));
    }
  }

  void SettingsFrame::setSectionTabs(
      const std::vector<SettingsSectionTab>& tabs,
      std::size_t activeIndex,
      std::function<void(std::size_t index, std::string_view id)> onChanged
  ) {
    if (!m_sectionBar) {
      return;
    }
    while (!m_sectionBar->children().empty()) {
      m_sectionBar->removeChild(m_sectionBar->children().back().get());
    }
    m_sectionSelector = nullptr;
    const bool show = tabs.size() > 1;
    m_sectionBar->setVisible(show);
    m_sectionBar->setParticipatesInLayout(show);
    if (tabs.empty()) {
      return;
    }
    auto seg = std::make_unique<Segmented>();
    seg->setScale(m_scale);
    for (const auto& tab : tabs) {
      if (tab.glyph.empty()) {
        seg->addOption(tab.label);
      } else {
        seg->addOption(tab.label, tab.glyph);
      }
    }
    seg->setSelectedIndexSilently(std::min(activeIndex, tabs.size() - 1));
    if (onChanged) {
      std::vector<std::string> ids;
      ids.reserve(tabs.size());
      for (const auto& tab : tabs) {
        ids.push_back(tab.id);
      }
      seg->setOnChange([cb = std::move(onChanged), ids = std::move(ids)](std::size_t idx) {
        if (idx < ids.size()) {
          cb(idx, ids[idx]);
        }
      });
    }
    m_sectionSelector = static_cast<Segmented*>(m_sectionBar->addChild(std::move(seg)));
  }

  void SettingsFrame::setHeaderTitle(std::string_view title, std::string_view glyph) {
    if (m_headerTitle) {
      m_headerTitle->setText(title);
    }
    if (m_headerGlyph) {
      m_headerGlyph->setGlyph(glyph);
      m_headerGlyph->setVisible(!glyph.empty());
      m_headerGlyph->setParticipatesInLayout(!glyph.empty());
    }
  }

  void SettingsFrame::setStatusMessage(std::string_view message, bool error) {
    if (!m_statusBanner || !m_statusLabel) {
      return;
    }
    updateSettingsStatusBanner(*m_statusBanner, *m_statusLabel, message, error);
    const bool show = !message.empty();
    m_statusBanner->setVisible(show);
    m_statusBanner->setParticipatesInLayout(show);
  }

  void SettingsFrame::clearStatusMessage() { setStatusMessage({}, false); }

  void SettingsFrame::setTemporaryAdvancedReveal(bool visible, std::string_view message) {
    if (!m_revealBanner || !m_revealLabel) {
      return;
    }
    if (!message.empty()) {
      updateSettingsStatusBanner(*m_revealBanner, *m_revealLabel, message, false);
    }
    m_revealBanner->setVisible(visible);
    m_revealBanner->setParticipatesInLayout(visible);
  }

  void SettingsFrame::setEmptyState(std::string_view title, std::string_view description) {
    if (!m_emptyHost) {
      return;
    }
    while (!m_emptyHost->children().empty()) {
      m_emptyHost->removeChild(m_emptyHost->children().back().get());
    }
    m_emptyHost->addChild(makeSettingsEmptyCategoryState(
        std::string(title),
        std::string(description),
        "settings",
        m_scale
    ));
  }

  void SettingsFrame::showEmptyState(bool show) {
    if (m_emptyHost) {
      m_emptyHost->setVisible(show);
      m_emptyHost->setParticipatesInLayout(show);
    }
    if (m_contentScroll) {
      m_contentScroll->setVisible(!show);
      m_contentScroll->setParticipatesInLayout(!show);
    }
  }

  void SettingsFrame::scrollToTarget(const Node* target, float margin) {
    if (m_contentScroll && target) {
      scrollNodeIntoScrollView(*m_contentScroll, m_contentScrollState, *target, margin);
    }
  }

  void SettingsFrame::setSidebarWidth(float width) {
    m_sidebarWidth = std::clamp(width, m_minSidebarWidth, m_maxSidebarWidth);
    if (m_sidebar) {
      m_sidebar->setMinWidth(m_sidebarWidth * m_scale);
      m_sidebar->setMaxWidth(m_sidebarWidth * m_scale);
    }
  }

  bool SettingsFrame::handlePointer(const PointerEvent& event, float x, float y) {
    if (!m_resizableSidebar || !m_sidebar || !m_sidebarDivider.visible()) {
      return false;
    }
    return m_sidebarDivider.handlePointer(event, x, y, m_sidebarWidth);
  }

  void SettingsFrame::detach() {
    m_sidebarDivider.detachNode();
    m_root = nullptr;
    m_sidebar = nullptr;
    m_searchInput = nullptr;
    m_sidebarNav = nullptr;
    m_sidebarFooter = nullptr;
    m_contentColumn = nullptr;
    m_headerRow = nullptr;
    m_headerGlyph = nullptr;
    m_headerTitle = nullptr;
    m_headerActions = nullptr;
    m_closeButton = nullptr;
    m_subtitleLabel = nullptr;
    m_sectionBar = nullptr;
    m_sectionSelector = nullptr;
    m_statusBanner = nullptr;
    m_statusLabel = nullptr;
    m_revealBanner = nullptr;
    m_revealLabel = nullptr;
    m_contentScroll = nullptr;
    m_contentScrollState = nullptr;
    m_contentBody = nullptr;
    m_emptyHost = nullptr;
  }

} // namespace ui
