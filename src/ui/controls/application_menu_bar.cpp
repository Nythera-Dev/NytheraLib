#include "ui/controls/application_menu_bar.h"

#include "render/scene/node.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "wayland/wayland_connection.h"

#include <cmath>
#include <utility>

ApplicationMenuBar::ApplicationMenuBar(WaylandConnection& wayland, AnimationManager& animations)
    : m_wayland(wayland), m_animations(animations) {}

ApplicationMenuBar::~ApplicationMenuBar() { detach(); }

void ApplicationMenuBar::attach(
    Flex& appBar,
    float controlHeight,
    std::vector<std::string> menuLabels,
    OpenCallback onOpen
) {
  detach();
  m_onOpen = std::move(onOpen);
  m_attachment = std::make_shared<int>(0);
  const auto attachment = std::weak_ptr(m_attachment);

  auto menuItems = std::make_unique<Flex>();
  menuItems->setAlign(FlexAlign::Center);
  menuItems->setGap(Style::spaceXs);
  m_menuItems = menuItems.get();
  m_buttons.reserve(menuLabels.size());
  for (std::size_t index = 0; index < menuLabels.size(); ++index) {
    auto item = std::make_unique<Button>();
    item->setText(menuLabels[index]);
    item->setVariant(ButtonVariant::Tab);
    if (index != 0)
      item->setFontSize(Style::fontSizeCaption);
    item->setControlHeight(controlHeight);
    item->setPadding(0.0F, Style::spaceSm);
    auto* button = item.get();
    m_buttons.push_back(button);
    item->setOnClick([this, attachment, index, button] {
      if (!attachment.expired())
        open(index, button);
    });
    item->setOnEnter([this, attachment, index] {
      if (attachment.expired())
        return;
      m_hoveredMenu = index;
      updateUnderline();
    });
    item->setOnLeave([this, attachment, index] {
      if (!attachment.expired() && m_hoveredMenu == index) {
        m_hoveredMenu.reset();
        updateUnderline();
      }
    });
    menuItems->addChild(std::move(item));
  }

  auto underline = std::make_unique<Box>();
  underline->setFill(colorSpecFromRole(ColorRole::Primary));
  underline->setRadius(1.0F);
  underline->setFrameSize(0.0F, 2.0F);
  underline->setOpacity(0.0F);
  underline->setHitTestVisible(false);
  underline->setParticipatesInLayout(false);
  underline->setZIndex(1);
  m_underline = underline.get();
  menuItems->addChild(std::move(underline));
  appBar.addChild(std::move(menuItems));

  auto compact = std::make_unique<Button>();
  compact->setVariant(ButtonVariant::Ghost);
  compact->useForegroundHover();
  compact->setControlHeight(controlHeight);
  compact->setPadding(5.0F);
  compact->setGlyph("menu-2");
  compact->setTooltip("Open application menu");
  m_compactMenuButton = compact.get();
  compact->setOnClick([this, attachment, compactButton = compact.get()] {
    if (!attachment.expired())
      open(0, compactButton);
  });
  appBar.addChild(std::move(compact));
  setVisible(m_visible);
  syncResponsiveWidth(640);
}

void ApplicationMenuBar::detach() {
  m_attachment.reset();
  m_onOpen = {};
  m_animations.cancel(m_underlineAnimation);
  m_underlineAnimation = 0;
  m_menuItems = nullptr;
  m_buttons.clear();
  m_compactMenuButton = nullptr;
  m_underline = nullptr;
  m_activeMenu.reset();
  m_hoveredMenu.reset();
}

void ApplicationMenuBar::setVisible(bool visible) {
  m_visible = visible;
  if (m_menuItems && m_compactMenuButton) {
    const bool collapse = !m_visible || m_collapsed;
    m_menuItems->setVisible(!collapse);
    m_menuItems->setParticipatesInLayout(!collapse);
    m_compactMenuButton->setVisible(collapse);
    m_compactMenuButton->setParticipatesInLayout(collapse);
    updateUnderline();
  }
}

void ApplicationMenuBar::syncResponsiveWidth(int surfaceWidth) {
  if (!m_menuItems || !m_compactMenuButton)
    return;
  const bool collapse = surfaceWidth < 640;
  if (collapse != m_collapsed) {
    m_collapsed = collapse;
    setVisible(m_visible);
  }
}

void ApplicationMenuBar::setActiveMenu(std::optional<std::size_t> index) {
  m_activeMenu = index;
  updateUnderline();
}

std::optional<std::size_t> ApplicationMenuBar::menuAtScenePoint(float sx, float sy) const noexcept {
  if (collapsed()) {
    return std::nullopt;
  }
  for (std::size_t index = 0; index < m_buttons.size(); ++index) {
    const Button* button = m_buttons[index];
    if (button == nullptr || !button->visible()) {
      continue;
    }
    float bx = 0.0F;
    float by = 0.0F;
    Node::absolutePosition(button, bx, by);
    if (sx >= bx && sx < bx + button->width() && sy >= by && sy < by + button->height()) {
      return index;
    }
  }
  return std::nullopt;
}

bool ApplicationMenuBar::switchMenuAtScenePoint(float sx, float sy) {
  if (!m_activeMenu.has_value()) {
    return false;
  }
  const auto target = menuAtScenePoint(sx, sy);
  if (!target.has_value() || *target == *m_activeMenu) {
    return false;
  }
  open(*target, m_buttons[*target]);
  return true;
}

Button* ApplicationMenuBar::menuButton(std::size_t index) const noexcept {
  return index < m_buttons.size() ? m_buttons[index] : nullptr;
}

void ApplicationMenuBar::open(std::size_t index, Button* button) {
  if (!button || !m_onOpen)
    return;
  float x = 0.0F;
  float y = 0.0F;
  Node::absolutePosition(button, x, y);
  m_onOpen(
      index,
      x,
      y + button->height(),
      m_wayland.lastInputSource() == WaylandSeat::InputSource::Keyboard
  );
}

void ApplicationMenuBar::updateUnderline() {
  if (!m_underline)
    return;
  std::optional<std::size_t> target;
  if (!collapsed())
    target = m_activeMenu ? m_activeMenu : m_hoveredMenu;

  m_animations.cancel(m_underlineAnimation);
  m_underlineStartX = m_underline->x();
  m_underlineStartWidth = m_underline->width();
  const float startOpacity = m_underline->opacity();
  float targetX = m_underlineStartX;
  float targetWidth = m_underlineStartWidth;
  float targetY = m_underline->y();
  if (target && *target < m_buttons.size()) {
    const Button* button = m_buttons[*target];
    if (button && button->label()) {
      targetX = button->x() + button->label()->x();
      targetY = button->y() + button->height() - 2.0F;
      targetWidth = button->label()->width();
    } else {
      target.reset();
    }
  }
  const float targetOpacity = target ? 1.0F : 0.0F;
  m_underline->setPosition(m_underlineStartX, targetY);
  m_underlineAnimation = m_animations.animate(
      0.0F,
      1.0F,
      200.0F,
      Easing::EaseOutCubic,
      [this, targetX, targetWidth, startOpacity, targetOpacity](float progress) {
        if (!m_underline)
          return;
        m_underline->setPosition(std::lerp(m_underlineStartX, targetX, progress), m_underline->y());
        m_underline->setFrameSize(std::lerp(m_underlineStartWidth, targetWidth, progress), 2.0F);
        m_underline->setOpacity(std::lerp(startOpacity, targetOpacity, progress));
      },
      {},
      this
  );
}
