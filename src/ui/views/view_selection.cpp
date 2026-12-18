#include "ui/views/view_selection.h"

#include "render/scene/node.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/label.h"
#include "wayland/wayland_seat.h"

#include <algorithm>
#include <linux/input-event-codes.h>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace ui {

  namespace {
    constexpr ColorSpec kSelectedRowText{std::nullopt, Color{1.0F, 1.0F, 1.0F, 1.0F}};

    void updateRowChildColors(Node& node, const ColorSpec& color) {
      if (auto* label = dynamic_cast<Label*>(&node)) {
        label->setColor(color);
      } else if (auto* glyph = dynamic_cast<Glyph*>(&node)) {
        glyph->setColor(color);
      }
      for (const auto& child : node.children()) {
        if (child) {
          updateRowChildColors(*child, color);
        }
      }
    }
  } // namespace

  ColorSpec viewRowForeground(bool selected, bool hovered, ColorRole idleRole) {
    if (selected) {
      return kSelectedRowText;
    }
    if (hovered) {
      return colorSpecFromRole(ColorRole::OnHover);
    }
    return colorSpecFromRole(idleRole);
  }

  void applyViewRowState(Flex& row, bool selected, bool hovered) {
    if (selected) {
      row.setFill(colorSpecFromRole(ColorRole::PrimaryContainer));
      updateRowChildColors(row, kSelectedRowText);
    } else if (hovered) {
      row.setFill(colorSpecFromRole(ColorRole::Hover));
      updateRowChildColors(row, colorSpecFromRole(ColorRole::OnHover));
    } else {
      row.setFill(clearColorSpec());
    }
  }

  ViewSelectionController::PointerResult ViewSelectionController::handlePointerPress(
      std::size_t index,
      std::size_t itemCount,
      std::uint32_t button,
      std::uint32_t modifiers
  ) {
    if (index >= itemCount) {
      return {};
    }
    m_focusIndex = index;
    if (button == BTN_RIGHT) {
      if (m_selection.contains(index)) {
        return {.changed = false, .preserveSelection = true};
      }
      m_selection.select(index, itemCount, 0U);
      return {.changed = true, .preserveSelection = false};
    }
    if (button != BTN_LEFT) {
      return {};
    }
    const bool hasModifiers = (modifiers & (KeyMod::Ctrl | KeyMod::Shift)) != 0U;
    if (!hasModifiers && m_selection.contains(index)) {
      return {.changed = false, .preserveSelection = true};
    }
    const auto before = m_selection.indices();
    m_selection.select(index, itemCount, modifiers);
    return {.changed = before != m_selection.indices(), .preserveSelection = false};
  }

  std::optional<std::size_t> ViewSelectionController::handleKeyDown(
      std::size_t currentIndex,
      std::size_t itemCount,
      std::uint32_t key,
      std::uint32_t modifiers,
      std::size_t pageStride
  ) {
    if (itemCount == 0) {
      return std::nullopt;
    }
    const std::size_t clampedCurrent = std::min(currentIndex, itemCount - 1);
    std::optional<std::size_t> target;
    switch (key) {
    case XKB_KEY_Up:
      target = clampedCurrent > 0 ? clampedCurrent - 1 : 0;
      break;
    case XKB_KEY_Down:
      target = std::min(itemCount - 1, clampedCurrent + 1);
      break;
    case XKB_KEY_Home:
      target = 0;
      break;
    case XKB_KEY_End:
      target = itemCount - 1;
      break;
    case XKB_KEY_Page_Up:
      target = clampedCurrent > pageStride ? clampedCurrent - pageStride : 0;
      break;
    case XKB_KEY_Page_Down:
      target = std::min(itemCount - 1, clampedCurrent + std::max<std::size_t>(1, pageStride));
      break;
    case XKB_KEY_space:
      m_focusIndex = clampedCurrent;
      m_selection.select(clampedCurrent, itemCount, modifiers);
      return clampedCurrent;
    default:
      return std::nullopt;
    }

    m_focusIndex = *target;
    if ((modifiers & KeyMod::Ctrl) == 0U || (modifiers & KeyMod::Shift) != 0U) {
      m_selection.select(*target, itemCount, modifiers);
    }
    return target;
  }

  void ViewSelectionController::clear() {
    m_selection.clear();
    m_focusIndex.reset();
  }

  void ViewSelectionController::setSelected(std::size_t index, std::size_t itemCount) {
    if (index >= itemCount) {
      clear();
      return;
    }
    m_focusIndex = index;
    m_selection.select(index, itemCount, 0U);
  }

  void ViewSelectionController::clampToCount(std::size_t itemCount) {
    if (itemCount == 0) {
      clear();
      return;
    }
    std::set<std::size_t> kept;
    for (std::size_t index : m_selection.indices()) {
      if (index < itemCount) {
        kept.insert(index);
      }
    }
    m_selection.clear();
    for (std::size_t index : kept) {
      m_selection.insert(index);
    }
    if (m_focusIndex && *m_focusIndex >= itemCount) {
      m_focusIndex = itemCount - 1;
    }
  }

} // namespace ui
