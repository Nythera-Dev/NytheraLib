#pragma once

#include "cursor-shape-v1-client-protocol.h"
#include "ui/builders.h"
#include "ui/style.h"
#include "util/string_utils.h"

#include <algorithm>

// Internal to Widgets. The presenter owns the title and actions. Both catalogues
// use a stable name to restore selection when the visible indices change.
namespace picker {
  inline InputArea* initialFocus(Input* input) noexcept {
    return input ? input->inputArea() : nullptr;
  }
  class GridAdapter : public VirtualGridAdapter {
  public:
    std::size_t itemCount() const override { return m_visible.size(); }
    std::optional<std::size_t> indexOfName(std::string_view name) const {
      for (std::size_t i = 0; i < itemCount(); ++i)
        if (nameAt(m_visible[i]) == name)
          return i;
      return std::nullopt;
    }

    void filter(
        VirtualGridView& grid,
        std::string_view query,
        std::string_view category,
        std::string_view selection,
        std::string_view secondaryFilter = {}
    ) {
      const auto needle = StringUtils::toLower(query);
      m_visible.clear();
      for (std::size_t i = 0; i < catalogueSize(); ++i) {
        if (!category.empty() && !inCategory(i, category))
          continue;
        if (!secondaryFilter.empty() && !inSecondaryFilter(i, secondaryFilter))
          continue;
        if (needle.empty() || StringUtils::toLower(nameAt(i)).contains(needle))
          m_visible.push_back(i);
      }
      grid.setSelectedIndex(indexOfName(selection), false);
      grid.notifyDataChanged();
      grid.scrollView().setScrollOffset(0.0F);
    }

    void reveal(VirtualGridView& grid, std::string_view name) const {
      grid.setSelectedIndex(indexOfName(name), true);
    }

  protected:
    virtual std::size_t catalogueSize() const = 0;
    virtual std::string_view nameAt(std::size_t index) const = 0;
    virtual bool inCategory(std::size_t index, std::string_view category) const = 0;
    virtual bool inSecondaryFilter(std::size_t /*index*/, std::string_view /*filter*/) const {
      return true;
    }
    std::vector<std::size_t> m_visible;
  };

  struct SecondarySelect {
    Select** out = nullptr;
    const std::vector<std::string>* options = nullptr;
    std::size_t initialIndex = 0;
    float width = 160.0F;
  };

  struct Content {
    Input*& search;
    Select*& category;
    VirtualGridView*& grid;

    void append(
        Flex& parent,
        GridAdapter& adapter,
        float scale,
        float cellWidth,
        std::string placeholder,
        const std::vector<std::string>& categories,
        std::size_t initialCategory,
        const std::function<void(const std::string&)>& filter,
        std::function<void(std::optional<std::size_t>)> select,
        SecondarySelect secondary = {},
        float categoryWidth = 180.0F
    ) const {
      const bool compact = Style::embeddedControls();
      const float height = (compact ? Style::controlHeightSm : Style::controlHeight) * scale;
      auto filterRow = ui::row(
          {.align = FlexAlign::Center, .gap = Style::spaceSm * scale},
          ui::input(
              {.out = &search,
               .placeholder = std::move(placeholder),
               .fontSize = Style::fontSizeBody * scale,
               .controlHeight = height,
               .horizontalPadding = Style::spaceMd * scale,
               .clearButtonEnabled = true,
               .flexGrow = 1.0F,
               .onChange = filter}
          ),
          ui::select(
              {.out = &category,
               .options = categories,
               .selectedIndex = initialCategory,
               .fontSize = Style::fontSizeBody * scale,
               .controlHeight = height,
               .horizontalPadding = (compact ? Style::spaceXs : Style::spaceMd) * scale,
               .glyphSize = (compact ? Style::dropdownChevronSize : Style::fontSizeBody) * scale,
               .width = categoryWidth * scale,
               .onSelectionChanged = [input = &search, filter](std::size_t, std::string_view) {
                 filter((*input)->value());
               }}
          )
      );
      if (secondary.out != nullptr && secondary.options != nullptr) {
        filterRow->addChild(
            ui::select(
                {.out = secondary.out,
                 .options = *secondary.options,
                 .selectedIndex = secondary.initialIndex,
                 .fontSize = Style::fontSizeBody * scale,
                 .controlHeight = height,
                 .horizontalPadding = (compact ? Style::spaceXs : Style::spaceMd) * scale,
                 .glyphSize = (compact ? Style::dropdownChevronSize : Style::fontSizeBody) * scale,
                 .width = secondary.width * scale,
                 .onSelectionChanged = [input = &search, filter](std::size_t, std::string_view) {
                   filter((*input)->value());
                 }}
            )
        );
      }
      parent.addChild(std::move(filterRow));
      parent.addChild(
          ui::virtualGridView(
              {.out = &grid,
               .contentScale = scale,
               .minCellWidth = cellWidth * scale,
               .squareCells = true,
               .columnGap = Style::spaceXs * scale,
               .rowGap = Style::spaceXs * scale,
               .overscanRows = 2,
               .itemCursorShape = WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_POINTER,
               .adapter = &adapter,
               .flexGrow = 1.0F,
               .onSelectionChanged = std::move(select)}
          )
      );
    }
  };
} // namespace picker
