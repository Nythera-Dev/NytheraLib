#pragma once

#include "ui/palette.h"
#include "ui/style.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>

class Button;
class Flex;
class Node;

namespace ui {

  inline constexpr float kSidebarSubmenuIndent = 16.0F;
  inline constexpr float kSidebarGroupGap = 10.0F;
  inline constexpr float kSettingsSidebarDefaultWidth = 260.0F;
  inline constexpr float kSettingsSidebarMinWidth = 220.0F;
  inline constexpr float kSettingsSidebarMaxWidth = 420.0F;

  struct SidebarPaneStyle {
    ColorRole fillRole = ColorRole::SurfaceContainer;
    float fillOpacity = 0.62F;
    ColorRole borderRole = ColorRole::OutlineVariant;
    float borderOpacity = 0.42F;
    float borderWidth = 1.0F;
    float radius = Style::radiusMd;
    float padding = 7.0F;
    float gap = 3.0F;
  };

  void styleSidebarPane(Flex& pane, const SidebarPaneStyle& style = {});

  struct SidebarSectionOptions {
    std::string title;
    bool expanded = true;
    bool subsection = false;
    float scale = 1.0F;
    float rowIndent = kSidebarSubmenuIndent;
    float rowGap = 2.0F;
    std::string tabFocusKey;
    std::function<void(bool expanded)> onToggle;
    std::function<void(float sceneX, float sceneY)> onRightClick;
  };

  struct SidebarSectionNodes {
    std::unique_ptr<Flex> root;
    Button* header = nullptr;
    Flex* body = nullptr;
    bool expanded = true;

    void setExpanded(bool expanded);
  };

  [[nodiscard]] SidebarSectionNodes makeSidebarSection(SidebarSectionOptions options);

  struct SidebarNavRowOptions {
    std::string label;
    std::string icon;
    std::unique_ptr<Node> leadingNode;
    float leadingWidth = 0.0F;
    std::unique_ptr<Node> trailingNode;
    std::string tabFocusKey;
    std::string tooltip;
    bool selected = false;
    bool accentOnlySelection = false;
    bool muted = false;
    bool enabled = true;
    bool submenu = false;
    float scale = 1.0F;
    std::function<void()> onClick;
    std::function<void()> onMiddleClick;
    std::function<void(float sceneX, float sceneY)> onRightClick;
  };

  [[nodiscard]] std::unique_ptr<Button> makeSidebarNavRow(SidebarNavRowOptions options);

  [[nodiscard]] std::unique_ptr<Flex> makeSidebarInsertionLine(float height = 2.0F);

} // namespace ui
