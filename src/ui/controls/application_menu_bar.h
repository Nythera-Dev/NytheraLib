#pragma once

#include "render/animation/animation_manager.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class Button;
class Box;
class Flex;
class WaylandConnection;

// Shared application menu bar presentation. Applications retain ownership of menu entries,
// popup behavior, shortcuts, and visibility preferences.
class ApplicationMenuBar {
public:
  using OpenCallback = std::function<void(std::size_t index, float x, float y, bool fromKeyboard)>;

  ApplicationMenuBar(WaylandConnection& wayland, AnimationManager& animations);
  ~ApplicationMenuBar();

  ApplicationMenuBar(const ApplicationMenuBar&) = delete;
  ApplicationMenuBar& operator=(const ApplicationMenuBar&) = delete;

  void attach(
      Flex& appBar,
      float controlHeight,
      std::vector<std::string> menuLabels,
      OpenCallback onOpen
  );
  void detach();
  void setVisible(bool visible);
  void syncResponsiveWidth(int surfaceWidth);
  void setActiveMenu(std::optional<std::size_t> index);

  [[nodiscard]] bool collapsed() const noexcept { return !m_visible || m_collapsed; }
  [[nodiscard]] std::size_t menuCount() const noexcept { return m_buttons.size(); }
  [[nodiscard]] std::optional<std::size_t> menuAtScenePoint(float sx, float sy) const noexcept;
  bool switchMenuAtScenePoint(float sx, float sy);
  [[nodiscard]] Button* menuButton(std::size_t index) const noexcept;
  [[nodiscard]] Button* compactMenuButton() const noexcept { return m_compactMenuButton; }

private:
  void open(std::size_t index, Button* button);
  void updateUnderline();

  WaylandConnection& m_wayland;
  AnimationManager& m_animations;
  std::shared_ptr<int> m_attachment;
  OpenCallback m_onOpen;
  Flex* m_menuItems = nullptr;
  std::vector<Button*> m_buttons;
  Button* m_compactMenuButton = nullptr;
  Box* m_underline = nullptr;
  AnimationManager::Id m_underlineAnimation = 0;
  float m_underlineStartX = 0.0F;
  float m_underlineStartWidth = 0.0F;
  std::optional<std::size_t> m_activeMenu;
  std::optional<std::size_t> m_hoveredMenu;
  bool m_visible = true;
  bool m_collapsed = false;
};
