#pragma once

#include "ui/controls/flex.h"
#include "ui/dialogs/dialog_background_artwork.h"

#include <memory>

namespace ui {

  // Shared top-left diagonal and bottom-right contour SVG accents for detached
  // windows and dialogs. Attach behind window content and call layout() after
  // the root Flex has been laid out.
  class DialogCornerArtwork {
  public:
    void attach(Flex& root) {
      if (m_top != nullptr || m_bottom != nullptr) {
        return;
      }
      auto top =
          std::make_unique<DialogBackgroundArtwork>("top-left-diagonals.svg", 126.0F, 78.27F);
      m_top = top.get();
      root.addChild(std::move(top));
      auto bottom =
          std::make_unique<DialogBackgroundArtwork>("bottom-right-contour.svg", 78.0F, 46.0F);
      m_bottom = bottom.get();
      root.addChild(std::move(bottom));
    }

    void detach() noexcept {
      m_top = nullptr;
      m_bottom = nullptr;
    }

    void layout(Renderer& renderer, const Flex& root, float footerTop) {
      if (m_top != nullptr) {
        m_top->setPosition(2.0F, 2.0F);
        (void)m_top->load(renderer);
      }
      if (m_bottom != nullptr) {
        const float x = root.width() - m_bottom->width() - 7.0F;
        const float y = footerTop - m_bottom->height() - 5.0F;
        m_bottom->setVisible(x >= 2.0F && y >= 2.0F);
        m_bottom->setPosition(x, y);
        if (m_bottom->visible()) {
          (void)m_bottom->load(renderer);
        }
      }
    }

    [[nodiscard]] DialogBackgroundArtwork* topArtwork() const noexcept { return m_top; }
    [[nodiscard]] DialogBackgroundArtwork* bottomArtwork() const noexcept { return m_bottom; }

  private:
    DialogBackgroundArtwork* m_top = nullptr;
    DialogBackgroundArtwork* m_bottom = nullptr;
  };

} // namespace ui
