#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/branded_application_bar.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/select.h"
#include "ui/settings/application_branding_settings.h"

#include <cmath>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <memory>
#include <string>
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

  Button* findVisibleButton(Node& root) {
    if (auto* btn = dynamic_cast<Button*>(&root); btn != nullptr && btn->visible()) {
      return btn;
    }
    for (const auto& child : root.children()) {
      if (child && child->visible()) {
        if (auto* found = findVisibleButton(*child)) {
          return found;
        }
      }
    }
    return nullptr;
  }

  Label* findLabelWithText(Node& root, std::string_view text) {
    if (auto* label = dynamic_cast<Label*>(&root); label != nullptr && label->text() == text) {
      return label;
    }
    for (const auto& child : root.children()) {
      if (child) {
        if (auto* found = findLabelWithText(*child, text)) {
          return found;
        }
      }
    }
    return nullptr;
  }

} // namespace

int main() {
  StubRenderer renderer;

  // Serialization & metadata helpers.
  TEST_CHECK(ui::kDefaultApplicationBrandingMode == ui::ApplicationBrandingMode::Full);
  TEST_CHECK(ui::applicationBrandingModeKey(ui::ApplicationBrandingMode::Full) == "full");
  TEST_CHECK(ui::applicationBrandingModeKey(ui::ApplicationBrandingMode::Compact) == "glyph");
  TEST_CHECK(ui::applicationBrandingModeKey(ui::ApplicationBrandingMode::Off) == "off");
  TEST_CHECK(ui::parseApplicationBrandingMode("full") == ui::ApplicationBrandingMode::Full);
  TEST_CHECK(ui::parseApplicationBrandingMode("glyph") == ui::ApplicationBrandingMode::Compact);
  TEST_CHECK(ui::parseApplicationBrandingMode("off") == ui::ApplicationBrandingMode::Off);
  TEST_CHECK(!ui::parseApplicationBrandingMode("invalid").has_value());
  TEST_CHECK(ui::applicationBrandingModeIndex(ui::ApplicationBrandingMode::Full) == 0);
  constexpr auto applicationNameOnly = ui::ApplicationBrandingMode::ApplicationNameOnly;
  TEST_CHECK(ui::applicationBrandingModeIndex(applicationNameOnly) == 1);
  TEST_CHECK(ui::applicationBrandingModeIndex(ui::ApplicationBrandingMode::Compact) == 2);
  TEST_CHECK(ui::applicationBrandingModeIndex(ui::ApplicationBrandingMode::Off) == 3);
  TEST_CHECK(ui::applicationBrandingModeKey(applicationNameOnly) == "app_name");
  TEST_CHECK(ui::parseApplicationBrandingMode("app_name") == applicationNameOnly);
  TEST_CHECK(
      ui::applicationBrandingModeLabel(ui::ApplicationBrandingMode::Full) == "Full wordmark"
  );
  TEST_CHECK(
      ui::applicationBrandingModeLabel(ui::ApplicationBrandingMode::Compact) == "Compact (N)"
  );
  TEST_CHECK(ui::applicationBrandingModeLabel(ui::ApplicationBrandingMode::Off) == "Off");

  // BrandedApplicationBar presentation for two independent consumers.
  ui::BrandedApplicationBar filesBar({.applicationName = "Files"});
  TEST_CHECK(filesBar.applicationName() == "FILES");
  TEST_CHECK(filesBar.brandPrefixLabel()->text() == "NYTHERA");
  TEST_CHECK(filesBar.brandApplicationLabel()->text() == "FILES");
  TEST_CHECK(filesBar.brandPrefixLabel()->fontSize() == ui::kBrandedWordmarkFontSize);
  TEST_CHECK(filesBar.brandApplicationLabel()->fontSize() == ui::kBrandedWordmarkFontSize);
  TEST_CHECK(!filesBar.brandContainer()->hitTestVisible());
  TEST_CHECK(filesBar.brandVisible());
  TEST_CHECK(filesBar.brandApplicationLabel()->visible());

  ui::BrandedApplicationBar resonanceBar({.applicationName = "Resonance"});
  TEST_CHECK(resonanceBar.applicationName() == "RESONANCE");
  TEST_CHECK(resonanceBar.brandPrefixLabel()->text() == "NYTHERA");
  TEST_CHECK(resonanceBar.brandApplicationLabel()->text() == "RESONANCE");

  // Compact mode shows "N" and hides the application name.
  resonanceBar.setBrandingMode(ui::ApplicationBrandingMode::Compact);
  TEST_CHECK(resonanceBar.brandVisible());
  TEST_CHECK(resonanceBar.brandPrefixLabel()->text() == "N");
  TEST_CHECK(!resonanceBar.brandApplicationLabel()->visible());
  TEST_CHECK(!resonanceBar.brandApplicationLabel()->participatesInLayout());

  // Off mode hides the entire brand container.
  resonanceBar.setBrandingMode(ui::ApplicationBrandingMode::Off);
  TEST_CHECK(!resonanceBar.brandVisible());
  TEST_CHECK(!resonanceBar.brandContainer()->participatesInLayout());

  // Suppression hides the brand temporarily without mutating brandingMode().
  resonanceBar.setBrandingMode(ui::ApplicationBrandingMode::Full);
  TEST_CHECK(resonanceBar.brandVisible());
  resonanceBar.setBrandingSuppressed(true);
  TEST_CHECK(resonanceBar.brandingMode() == ui::ApplicationBrandingMode::Full);
  TEST_CHECK(!resonanceBar.brandVisible());
  resonanceBar.setBrandingSuppressed(false);
  TEST_CHECK(resonanceBar.brandVisible());
  TEST_CHECK(resonanceBar.brandPrefixLabel()->text() == "NYTHERA");
  TEST_CHECK(resonanceBar.brandApplicationLabel()->visible());

  const auto* appLabel = resonanceBar.brandApplicationLabel();
  const auto appColor = appLabel->color();
  resonanceBar.setBrandingMode(applicationNameOnly);
  TEST_CHECK(resonanceBar.brandVisible());
  TEST_CHECK(!resonanceBar.brandPrefixLabel()->visible());
  TEST_CHECK(!resonanceBar.brandPrefixLabel()->participatesInLayout());
  TEST_CHECK(appLabel->visible() && appLabel->participatesInLayout());
  TEST_CHECK(appLabel->text() == "RESONANCE");
  TEST_CHECK(appLabel->fontSize() == ui::kBrandedWordmarkFontSize);
  TEST_CHECK(appLabel->font().directDisplay);
  TEST_CHECK(appLabel->color() == appColor);
  TEST_CHECK(filesBar.brandPrefixLabel()->visible());

  // Background node receives hit-tests through non-hit-testable brand container.
  auto moveArea = std::make_unique<InputArea>();
  moveArea->setParticipatesInLayout(false);
  auto* rawMoveArea = static_cast<InputArea*>(filesBar.setBackgroundNode(std::move(moveArea)));
  TEST_CHECK(filesBar.backgroundNode() == rawMoveArea);
  TEST_CHECK(filesBar.children().front().get() == rawMoveArea);

  auto leading = std::make_unique<Label>();
  leading->setText("Admin");
  filesBar.addLeadingContent(std::move(leading));
  TEST_CHECK(filesBar.leadingSlot()->visible());

  auto trailing = std::make_unique<Button>();
  trailing->setText("Metadata");
  filesBar.addTrailingContent(std::move(trailing));
  TEST_CHECK(filesBar.trailingSlot()->visible());

  Flex& menuSlot = filesBar.menuSlot();
  TEST_CHECK(menuSlot.visible());
  TEST_CHECK(menuSlot.participatesInLayout());

  filesBar.setSize(900.0F, 48.0F);
  filesBar.layout(renderer);
  rawMoveArea->setSize(filesBar.width(), filesBar.height());
  rawMoveArea->layout(renderer);

  float bx = 0.0F;
  float by = 0.0F;
  Node::absolutePosition(filesBar.brandContainer(), bx, by);
  const float cx = bx + filesBar.brandContainer()->width() * 0.5F;
  const float cy = by + filesBar.brandContainer()->height() * 0.5F;
  InputDispatcher barDispatcher;
  barDispatcher.setSceneRoot(&filesBar);
  TEST_CHECK(barDispatcher.inputAreaAt(cx, cy) == rawMoveArea);

  // Shared branding settings row.
  Flex cardBody;
  ui::ApplicationBrandingMode observedMode = ui::ApplicationBrandingMode::Full;
  int changeCount = 0;
  Select* selectPtr = nullptr;
  auto* defaultRow = ui::addApplicationBrandingSettingsRow(
      cardBody,
      {
          .currentMode = ui::ApplicationBrandingMode::Full,
          .onChange =
              [&](ui::ApplicationBrandingMode mode) {
                observedMode = mode;
                ++changeCount;
              },
          .selectOut = &selectPtr,
      }
  );
  TEST_CHECK(defaultRow != nullptr);
  TEST_CHECK(selectPtr != nullptr);
  TEST_CHECK(selectPtr->selectedIndex() == 0);
  TEST_CHECK(selectPtr->selectedText() == "Full wordmark");
  TEST_CHECK(findLabelWithText(*defaultRow, "Branding") != nullptr);
  auto* defaultResetBtn = findVisibleButton(*defaultRow);
  TEST_CHECK(defaultResetBtn == nullptr || !defaultResetBtn->enabled());
  if (defaultResetBtn != nullptr && defaultResetBtn->parent() != nullptr) {
    TEST_CHECK(defaultResetBtn->parent()->opacity() == 0.0F);
    TEST_CHECK(!defaultResetBtn->parent()->hitTestVisible());
  }

  selectPtr->setSelectedIndex(1);
  TEST_CHECK(changeCount == 1);
  TEST_CHECK(observedMode == applicationNameOnly);
  TEST_CHECK(selectPtr->selectedText() == "Application name only");
  selectPtr->setSelectedIndex(2);
  TEST_CHECK(changeCount == 2);
  TEST_CHECK(observedMode == ui::ApplicationBrandingMode::Compact);
  TEST_CHECK(selectPtr->selectedText() == "Compact (N)");
  selectPtr->setSelectedIndex(3);
  TEST_CHECK(changeCount == 3);
  TEST_CHECK(observedMode == ui::ApplicationBrandingMode::Off);
  TEST_CHECK(selectPtr->selectedText() == "Off");

  Flex compactBody;
  Select* compactSelect = nullptr;
  int resetCount = 0;
  auto* compactRow = ui::addApplicationBrandingSettingsRow(
      compactBody,
      {
          .currentMode = ui::ApplicationBrandingMode::Compact,
          .onChange =
              [&](ui::ApplicationBrandingMode mode) {
                observedMode = mode;
                ++changeCount;
              },
          .onReset = [&] { ++resetCount; },
          .selectOut = &compactSelect,
      }
  );
  TEST_CHECK(compactRow != nullptr);
  TEST_CHECK(compactSelect != nullptr);
  TEST_CHECK(compactSelect->selectedIndex() == 2);
  auto* resetBtn = findVisibleButton(*compactRow);
  TEST_CHECK(resetBtn != nullptr);
  compactBody.setSize(600.0F, 80.0F);
  compactBody.layout(renderer);
  InputDispatcher settingsDispatcher;
  settingsDispatcher.setSceneRoot(&compactBody);
  float rx = 0.0F;
  float ry = 0.0F;
  Node::absolutePosition(resetBtn, rx, ry);
  const float rcx = rx + resetBtn->width() * 0.5F;
  const float rcy = ry + resetBtn->height() * 0.5F;
  settingsDispatcher.pointerMotion(rcx, rcy, 1);
  settingsDispatcher.pointerButton(rcx, rcy, BTN_LEFT, true, 2, 10, false);
  settingsDispatcher.pointerButton(rcx, rcy, BTN_LEFT, false, 3, 20, false);
  TEST_CHECK(resetCount == 1);

  // Search entry helper.
  const auto searchEntry = ui::makeApplicationBrandingSearchEntry(
      "appearance",
      "Appearance",
      "interface",
      "Interface",
      "brandingMode"
  );
  TEST_CHECK(searchEntry.categoryId == "appearance");
  TEST_CHECK(searchEntry.groupId == "interface");
  TEST_CHECK(searchEntry.settingKey == "brandingMode");
  TEST_CHECK(searchEntry.title == "Branding");
  TEST_CHECK(!searchEntry.keywords.empty());

  return 0;
}
