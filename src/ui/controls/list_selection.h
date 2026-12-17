#pragma once

#include "core/input/key_modifiers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <ranges>
#include <set>
#include <vector>

// Selection state for ordered lists. Indices identify displayed occurrences, so
// repeated values (for example duplicate playlist tracks) remain independently
// selectable. The owning view is responsible for clearing/remapping after a
// change to the displayed order.
class ListSelection {
public:
  using Container = std::set<std::size_t>;
  using const_iterator = Container::const_iterator;

  void select(std::size_t index, std::size_t itemCount, std::uint32_t modifiers) {
    if (index >= itemCount)
      return;
    apply(
        index,
        index,
        modifiers,
        [itemCount](std::size_t value) -> std::optional<std::size_t> {
          return value < itemCount ? std::optional(value) : std::nullopt;
        },
        [](std::size_t position) { return position; }
    );
  }

  void
  select(std::size_t position, const std::vector<std::size_t>& order, std::uint32_t modifiers) {
    if (position >= order.size())
      return;
    apply(
        position,
        order[position],
        modifiers,
        [&order](std::size_t value) -> std::optional<std::size_t> {
          const auto found = std::ranges::find(order, value);
          return found == order.end()
              ? std::nullopt
              : std::optional(static_cast<std::size_t>(found - order.begin()));
        },
        [&order](std::size_t index) { return order[index]; }
    );
  }

  void clear() noexcept {
    m_selected.clear();
    m_primary.reset();
    m_anchor.reset();
  }
  void insert(std::size_t index) { m_selected.insert(index); }
  [[nodiscard]] bool contains(std::size_t index) const { return m_selected.contains(index); }
  [[nodiscard]] bool empty() const noexcept { return m_selected.empty(); }
  [[nodiscard]] const_iterator begin() const noexcept { return m_selected.begin(); }
  [[nodiscard]] const_iterator end() const noexcept { return m_selected.end(); }
  [[nodiscard]] const Container& indices() const noexcept { return m_selected; }

  ListSelection& operator=(std::initializer_list<std::size_t> values) {
    m_selected = values;
    m_primary = m_selected.empty() ? std::nullopt : std::optional(*m_selected.rbegin());
    m_anchor = m_primary;
    return *this;
  }

private:
  template <typename FindPosition, typename ValueAt>
  void apply(
      std::size_t position,
      std::size_t index,
      std::uint32_t modifiers,
      FindPosition&& findPosition,
      ValueAt&& valueAt
  ) {
    const bool ctrl = (modifiers & KeyMod::Ctrl) != 0U;
    if ((modifiers & KeyMod::Shift) != 0U) {
      auto anchorPosition = m_anchor ? findPosition(*m_anchor) : std::nullopt;
      if (!anchorPosition && m_primary)
        anchorPosition = findPosition(*m_primary);
      const auto first = std::min(anchorPosition.value_or(position), position);
      const auto last = std::max(anchorPosition.value_or(position), position);
      m_anchor = valueAt(anchorPosition.value_or(position));
      if (!ctrl)
        m_selected.clear();
      for (auto i = first; i <= last; ++i)
        m_selected.insert(valueAt(i));
    } else if (ctrl) {
      if (!m_selected.erase(index))
        m_selected.insert(index);
      m_anchor = index;
    } else {
      m_selected = {index};
      m_anchor = index;
    }
    m_primary = index;
  }

  Container m_selected;
  std::optional<std::size_t> m_primary;
  std::optional<std::size_t> m_anchor;
};
