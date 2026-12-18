#pragma once

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

class Button;
class Flex;
class Label;
class ScrollView;

namespace ui {

  struct PreviewDetail {
    std::string label;
    std::string value;
  };

  struct PreviewPaneFrameOptions {
    std::string title = "Preview";
    std::string closeTooltip;
    float headerHeight = 0.0F;
    float bodyGap = 8.0F;
    float bodyPaddingTop = 0.0F;
    bool includeEmptyLabel = true;
    bool includeFooter = false;
    bool styleAsPane = true;
    std::function<void()> onClose;
  };

  class PreviewPaneFrame {
  public:
    [[nodiscard]] std::unique_ptr<Flex> build(PreviewPaneFrameOptions options = {});

    void setTitle(std::string_view title);
    void setEmptyMessage(std::string_view message);
    void showEmpty(bool empty);
    void detach();

    [[nodiscard]] Flex* root() const noexcept { return m_root; }
    [[nodiscard]] Flex* header() const noexcept { return m_header; }
    [[nodiscard]] Label* titleLabel() const noexcept { return m_titleLabel; }
    [[nodiscard]] Button* closeButton() const noexcept { return m_closeButton; }
    [[nodiscard]] ScrollView* scrollView() const noexcept { return m_scroll; }
    [[nodiscard]] Flex* body() const noexcept { return m_body; }
    [[nodiscard]] Flex* footer() const noexcept { return m_footer; }
    [[nodiscard]] Label* emptyLabel() const noexcept { return m_empty; }

  private:
    Flex* m_root = nullptr;
    Flex* m_header = nullptr;
    Label* m_titleLabel = nullptr;
    Button* m_closeButton = nullptr;
    ScrollView* m_scroll = nullptr;
    Flex* m_body = nullptr;
    Flex* m_footer = nullptr;
    Label* m_empty = nullptr;
  };

  void stylePreviewPaneSurface(Flex& pane);

  void buildPreviewDetails(
      Flex& container,
      std::span<const PreviewDetail> details,
      float availableWidth
  );

} // namespace ui
