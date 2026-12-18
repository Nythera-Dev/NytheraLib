#pragma once

#include "ui/controls/list_selection.h"
#include "ui/palette.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>

class Flex;

namespace ui {

  // Applies the shared virtual list row background and updates direct/descendant
  // Label/Glyph foregrounds for selected (#FFFFFF) and hovered (OnHover) states.
  void applyViewRowState(Flex& row, bool selected, bool hovered);

  [[nodiscard]] ColorSpec viewRowForeground(
      bool selected,
      bool hovered,
      ColorRole idleRole = ColorRole::OnSurface
  );

  class ViewSelectionController {
  public:
    struct PointerResult {
      bool changed = false;
      bool preserveSelection = false;
    };

    PointerResult handlePointerPress(
        std::size_t index,
        std::size_t itemCount,
        std::uint32_t button,
        std::uint32_t modifiers
    );

    // Returns the new focus index if a navigation key was handled.
    std::optional<std::size_t> handleKeyDown(
        std::size_t currentIndex,
        std::size_t itemCount,
        std::uint32_t key,
        std::uint32_t modifiers,
        std::size_t pageStride = 10
    );

    void clear();
    void setSelected(std::size_t index, std::size_t itemCount);
    void clampToCount(std::size_t itemCount);

    [[nodiscard]] bool isSelected(std::size_t index) const noexcept {
      return m_selection.contains(index);
    }
    [[nodiscard]] bool empty() const noexcept { return m_selection.empty(); }
    [[nodiscard]] const std::set<std::size_t>& indices() const noexcept {
      return m_selection.indices();
    }
    [[nodiscard]] const ListSelection& selection() const noexcept { return m_selection; }
    [[nodiscard]] ListSelection& selection() noexcept { return m_selection; }
    [[nodiscard]] std::optional<std::size_t> focusIndex() const noexcept { return m_focusIndex; }
    void setFocusIndex(std::optional<std::size_t> index) noexcept { m_focusIndex = index; }

  private:
    ListSelection m_selection;
    std::optional<std::size_t> m_focusIndex;
  };

} // namespace ui
