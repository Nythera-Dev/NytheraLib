#pragma once

#include "ui/controls/flex.h"
#include "ui/style.h"

#include <memory>

class Renderer;

namespace ui {

  // Shared horizontal table row viewport: clips overflowing cells while positioning a
  // non-layout horizontal strip at -scrollOffset so row content tracks TableHeader.
  class TableRowViewport : public Flex {
  public:
    explicit TableRowViewport(
        float gap = Style::spaceSm,
        float verticalPadding = 0.0F,
        float sidePadding = Style::spaceSm
    );

    [[nodiscard]] Flex* strip() const noexcept { return m_strip; }

    static void configureCell(Flex& cell, float width, float textInset = 0.0F);
    [[nodiscard]] static std::unique_ptr<Flex> makeCell(float width, float textInset = 0.0F);

    void setStripMetrics(float gap, float verticalPadding, float sidePadding);
    void setSidePadding(float sidePadding);
    void applyViewport(Renderer& renderer, float contentWidth, float rowHeight, float scrollOffset);

  protected:
    void doLayout(Renderer& renderer) override;

  private:
    Flex* m_strip = nullptr;
    float m_verticalPadding = 0.0F;
  };

} // namespace ui
