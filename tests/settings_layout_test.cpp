#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "test_check.h"
#include "ui/builders.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/toggle.h"
#include "ui/settings_layout.h"
#include "ui/typography.h"

#include <cmath>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace {

  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view text,
        float fontSize,
        const TextFont&,
        float maxWidth,
        int maxLines,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      constexpr float kAdvance = 8.0F;
      const float natural = static_cast<float>(text.size()) * kAdvance;
      float width = natural;
      int lineCount = text.empty() ? 0 : 1;
      if (maxWidth > 0.0F && natural > maxWidth) {
        const float perLine = std::floor(maxWidth / kAdvance) * kAdvance;
        lineCount = perLine > 0.0F ? static_cast<int>(std::ceil(natural / perLine)) : 1;
        if (maxLines > 0) {
          lineCount = std::min(lineCount, maxLines);
        }
        width = maxWidth;
      }
      return TextMetrics{
          .width = width,
          .right = width,
          .bottom = fontSize * static_cast<float>(lineCount),
          .lineCount = lineCount,
      };
    }

    TextMetrics measureFont(float fontSize, const TextFont&) override {
      return TextMetrics{.bottom = fontSize};
    }
    void measureTextCursorStops(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        std::vector<float>&,
        const TextFont&
    ) override {}
    void measureTextCursorStopsWrapped(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        float,
        std::vector<TextCursorStop>&,
        const TextFont&
    ) override {}
    TextMetrics measureGlyph(char32_t, float) override {
      return {.width = 16.0F, .right = 16.0F, .bottom = 16.0F};
    }
    TextureManager& textureManager() override { std::abort(); }
    [[nodiscard]] float renderScale() const noexcept override { return 1.0F; }
  };

} // namespace

int main() {
  StubRenderer renderer;
  const auto dialogueTitle = typographyStyle(TypographyRole::DialogueTitle);
  TEST_CHECK(dialogueTitle.fontSize == 20.0F);
  TEST_CHECK(dialogueTitle.fontWeight == FontWeight::Bold);
  const auto pageHeading = typographyStyle(TypographyRole::PageHeading, 1.25F);
  TEST_CHECK(pageHeading.fontSize == 25.0F);
  TEST_CHECK(pageHeading.fontWeight == FontWeight::Bold);
  const auto sectionHeading = typographyStyle(TypographyRole::SectionHeading);
  TEST_CHECK(sectionHeading.fontSize == 16.0F);
  TEST_CHECK(sectionHeading.fontWeight == FontWeight::Bold);
  const auto bodyStyle = typographyStyle(TypographyRole::Body);
  TEST_CHECK(bodyStyle.fontSize == 14.0F);
  TEST_CHECK(bodyStyle.fontWeight == FontWeight::Bold);
  const auto supportingText = typographyStyle(TypographyRole::SupportingText, 1.5F);
  TEST_CHECK(supportingText.fontSize == 19.5F);
  TEST_CHECK(supportingText.fontWeight == FontWeight::Normal);

  auto root = ui::column({.align = FlexAlign::Stretch, .width = 640.0F});

  Flex* body = ui::makeSettingsCard(*root, "Appearance", 1.0F);
  TEST_CHECK(body != nullptr);

  bool resetCalled = false;
  auto* row = ui::makeSettingsRow(
      *body,
      {
          .title = "Show menu bar",
          .subtitle = "Display the top application menu bar.",
          .control = ui::toggle({.checked = true}),
          .showReset = true,
          .onReset = [&] { resetCalled = true; },
      }
  );
  TEST_CHECK(row != nullptr);
  TEST_CHECK(body->children().size() == 1);
  TEST_CHECK(row->children().size() == 2);

  auto* customRow = ui::makeSettingsRow(
      *body,
      {
          .title = "Custom styled row",
          .subtitle = "Indented bold row with custom spacing.",
          .control = ui::toggle({.checked = false}),
          .titleWeight = FontWeight::Bold,
          .justify = FlexJustify::SpaceBetween,
          .labelIndent = 16.0F,
          .textGap = 4.0F,
          .controlsGap = 8.0F,
          .rowGap = 4.0F,
          .paddingV = 2.0F,
          .minHeight = 40.0F,
      }
  );
  TEST_CHECK(customRow != nullptr);
  TEST_CHECK(body->children().size() == 2);
  TEST_CHECK(customRow->justify() == FlexJustify::SpaceBetween);
  auto* customTextCol = dynamic_cast<Flex*>(customRow->children().front().get());
  TEST_CHECK(customTextCol != nullptr);
  auto* customTitle = dynamic_cast<Label*>(customTextCol->children().front().get());
  TEST_CHECK(customTitle != nullptr);

  Flex* bannerPtr = nullptr;
  Label* messagePtr = nullptr;
  auto banner = ui::makeSettingsStatusBanner({
      .message = "Initial error",
      .error = true,
      .onDismiss = [] {},
      .out = &bannerPtr,
      .messageOut = &messagePtr,
  });
  TEST_CHECK(bannerPtr != nullptr && messagePtr != nullptr);
  TEST_CHECK(bannerPtr->visible());
  ui::updateSettingsStatusBanner(*bannerPtr, *messagePtr, "", false);
  TEST_CHECK(!bannerPtr->visible());
  root->addChild(std::move(banner));

  auto navBtn = ui::makeSettingsSidebarNavButton("settings", "General", 1.0F, true, [] {});
  TEST_CHECK(navBtn != nullptr);
  TEST_CHECK(navBtn->variant() == ButtonVariant::TabActive);
  root->addChild(std::move(navBtn));

  auto emptyState = ui::makeSettingsEmptyCategoryState("General", "Planned for a future update.");
  TEST_CHECK(emptyState != nullptr);
  root->addChild(std::move(emptyState));

  root->layout(renderer);
  TEST_CHECK(root->height() > 0.0F);
  TEST_CHECK(!resetCalled);
  return 0;
}
