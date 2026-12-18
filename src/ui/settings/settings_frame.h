#pragma once

#include "ui/palette.h"
#include "ui/style.h"
#include "ui/views/pane_divider.h"
#include "ui/views/sidebar_pane.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Button;
class Flex;
class Glyph;
class Input;
class Label;
class Node;
struct PointerEvent;
class RovingListNavHost;
class ScrollView;
struct ScrollViewState;
class Segmented;

namespace ui {

  struct SettingsSidebarItem {
    std::string id;
    std::string label;
    std::string glyph;
    std::string tabFocusKey;
    bool selected = false;
    bool indented = false;
    bool muted = false;
    std::function<void()> onSelect;
    std::function<void(float sceneX, float sceneY)> onRightClick;
    std::function<void(Flex&)> afterItem;
  };

  struct SettingsSidebarGroup {
    std::string id;
    std::string title;
    bool expanded = true;
    std::vector<SettingsSidebarItem> items;
    std::function<void(bool expanded)> onToggle;
  };

  struct SettingsSectionTab {
    std::string id;
    std::string label;
    std::string glyph;
  };

  struct SettingsFrameOptions {
    float scale = 1.0F;
    float sidebarWidth = kSettingsSidebarDefaultWidth;
    float minSidebarWidth = kSettingsSidebarMinWidth;
    float maxSidebarWidth = kSettingsSidebarMaxWidth;
    bool resizableSidebar = true;
    bool showSidebar = true;
    std::string sidebarTitle = "Settings";
    bool showSearch = true;
    std::string searchPlaceholder = "Search settings...";
    std::string searchQuery;
    std::string headerTitle;
    std::string headerGlyph;
    std::string subtitle;
    bool showCloseButton = true;
    bool temporaryAdvancedReveal = false;
    std::string temporaryRevealMessage =
        "Showing an Advanced setting temporarily. Your saved filter preference is unchanged.";
    ScrollViewState* sidebarScrollState = nullptr;
    ScrollViewState* contentScrollState = nullptr;
    std::function<void(std::string_view query)> onSearchChanged;
    std::function<void()> onClose;
    std::function<void()> onDismissTemporaryReveal;
    std::function<void(float width)> onSidebarWidthChanged;
    std::function<void(float width)> onSidebarWidthCommitted;
    std::function<void(std::uint32_t shape)> onSetCursorShape;
    std::function<void()> onCancelPointerCapture;
    std::function<void()> onPointerLeave;
    std::function<void()> onRequestLayout;
    std::function<void()> onRequestRedraw;
  };

  class SettingsFrame {
  public:
    [[nodiscard]] std::unique_ptr<Flex> build(SettingsFrameOptions options = {});

    // Populates a flat sidebar list (e.g. Files, Resonance).
    void setSidebarItems(const std::vector<SettingsSidebarItem>& items);
    // Populates collapsible sidebar groups (e.g. Shell's 6-group hierarchy).
    void setSidebarGroups(const std::vector<SettingsSidebarGroup>& groups);
    // Populates the animated mutually exclusive section selector (180 ms EaseOutCubic pill).
    void setSectionTabs(
        const std::vector<SettingsSectionTab>& tabs,
        std::size_t activeIndex,
        std::function<void(std::size_t index, std::string_view id)> onChanged
    );

    void setHeaderTitle(std::string_view title, std::string_view glyph = {});
    void setStatusMessage(std::string_view message, bool error = false);
    void clearStatusMessage();
    void setTemporaryAdvancedReveal(bool visible, std::string_view message = {});
    void setEmptyState(std::string_view title, std::string_view description);
    void showEmptyState(bool show);
    void scrollToTarget(const Node* target, float margin = 12.0F);
    bool handlePointer(const PointerEvent& event, float x, float y);
    void setSidebarWidth(float width);
    [[nodiscard]] float sidebarWidth() const noexcept { return m_sidebarWidth; }
    [[nodiscard]] PaneDivider& sidebarDivider() noexcept { return m_sidebarDivider; }
    void detach();

    [[nodiscard]] Flex* root() const noexcept { return m_root; }
    [[nodiscard]] Flex* sidebar() const noexcept { return m_sidebar; }
    [[nodiscard]] Input* searchInput() const noexcept { return m_searchInput; }
    [[nodiscard]] RovingListNavHost* sidebarNav() const noexcept { return m_sidebarNav; }
    [[nodiscard]] Flex* sidebarFooter() const noexcept { return m_sidebarFooter; }
    [[nodiscard]] Flex* headerRow() const noexcept { return m_headerRow; }
    [[nodiscard]] Flex* headerActions() const noexcept { return m_headerActions; }
    [[nodiscard]] Button* closeButton() const noexcept { return m_closeButton; }
    [[nodiscard]] Segmented* sectionSelector() const noexcept { return m_sectionSelector; }
    [[nodiscard]] ScrollView* contentScroll() const noexcept { return m_contentScroll; }
    [[nodiscard]] Flex* contentBody() const noexcept { return m_contentBody; }
    [[nodiscard]] Flex* statusBanner() const noexcept { return m_statusBanner; }

  private:
    void addNavItemTo(Flex& parent, const SettingsSidebarItem& item);

    float m_scale = 1.0F;
    float m_sidebarWidth = kSettingsSidebarDefaultWidth;
    float m_minSidebarWidth = kSettingsSidebarMinWidth;
    float m_maxSidebarWidth = kSettingsSidebarMaxWidth;
    bool m_resizableSidebar = true;
    PaneDivider m_sidebarDivider;
    Flex* m_root = nullptr;
    Flex* m_sidebar = nullptr;
    Input* m_searchInput = nullptr;
    RovingListNavHost* m_sidebarNav = nullptr;
    Flex* m_sidebarFooter = nullptr;
    Flex* m_contentColumn = nullptr;
    Flex* m_headerRow = nullptr;
    Glyph* m_headerGlyph = nullptr;
    Label* m_headerTitle = nullptr;
    Flex* m_headerActions = nullptr;
    Button* m_closeButton = nullptr;
    Label* m_subtitleLabel = nullptr;
    Flex* m_sectionBar = nullptr;
    Segmented* m_sectionSelector = nullptr;
    Flex* m_statusBanner = nullptr;
    Label* m_statusLabel = nullptr;
    Flex* m_revealBanner = nullptr;
    Label* m_revealLabel = nullptr;
    ScrollView* m_contentScroll = nullptr;
    ScrollViewState* m_contentScrollState = nullptr;
    Flex* m_contentBody = nullptr;
    Flex* m_emptyHost = nullptr;
  };

} // namespace ui
