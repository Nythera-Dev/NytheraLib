#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/button.h"
#include "ui/controls/glyph.h"
#include "ui/controls/flex.h"
#include "ui/controls/label.h"
#include "ui/controls/roving_list_nav.h"
#include "ui/controls/segmented.h"
#include "ui/settings/settings_disclosure.h"
#include "ui/settings/settings_frame.h"
#include "ui/settings_layout.h"
#include "wayland/wayland_seat.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <string>
#include <vector>

namespace {

  class StubRenderer final : public Renderer {
  public:
    TextMetrics measureText(
        std::string_view text,
        float fontSize,
        const TextFont&,
        float maxWidth,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      float width = static_cast<float>(text.size()) * 8.0F;
      if (maxWidth > 0.0F && width > maxWidth) {
        width = maxWidth;
      }
      return TextMetrics{.width = width, .right = width, .bottom = fontSize, .lineCount = 1};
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
  InputDispatcher dispatcher;

  // Test independent multi-group disclosure in DefaultFirstOrAll mode.
  ui::SettingsDisclosureState disclosure(ui::SettingsDisclosureState::Mode::DefaultFirstOrAll);
  disclosure.setExpandAllByDefault(false);
  disclosure.ensureScopeInitialized("appearance:theme", {"palette", "surface", "extras"});
  TEST_CHECK(disclosure.isExpanded("appearance:theme", "palette"));
  TEST_CHECK(!disclosure.isExpanded("appearance:theme", "surface"));
  disclosure.toggle("appearance:theme", "surface");
  TEST_CHECK(disclosure.isExpanded("appearance:theme", "palette"));
  TEST_CHECK(disclosure.isExpanded("appearance:theme", "surface"));

  // Build SettingsFrame with collapsible sidebar groups, Segmented section selector, and cards.
  ui::SettingsFrame frame;
  std::string selectedCat;
  std::string selectedSec;

  auto root = frame.build({
      .scale = 1.0F,
      .showSidebar = true,
      .showSearch = true,
      .headerTitle = "Appearance",
      .headerGlyph = "palette",
      .showCloseButton = true,
  });
  TEST_CHECK(frame.sidebarWidth() == ui::kSettingsSidebarDefaultWidth);

  frame.setSidebarGroups({
      {
          .id = "personalisation",
          .title = "Personalisation",
          .expanded = true,
          .items = {
              {
                  .id = "appearance",
                  .label = "Appearance",
                  .glyph = "palette",
                  .selected = true,
                  .onSelect = [&] { selectedCat = "appearance"; },
              },
              {
                  .id = "wallpaper",
                  .label = "Wallpaper",
                  .glyph = "photo",
                  .onSelect = [&] { selectedCat = "wallpaper"; },
              },
          },
      },
      {
          .id = "desktop",
          .title = "Desktop & Interface",
          .expanded = true,
          .items = {
              {
                  .id = "bars",
                  .label = "Bars",
                  .glyph = "layout-navbar",
                  .onSelect = [&] { selectedCat = "bars"; },
              },
              {
                  .id = "bar:main",
                  .label = "Top Bar",
                  .glyph = "layout-navbar",
                  .indented = true,
                  .onSelect = [&] { selectedCat = "bar:main"; },
              },
          },
      },
  });

  frame.setSectionTabs(
      {
          {.id = "theme", .label = "Theme"},
          {.id = "interface", .label = "Interface"},
          {.id = "transparency", .label = "Transparency"},
      },
      0,
      [&](std::size_t, std::string_view id) { selectedSec = std::string(id); }
  );
  TEST_CHECK(frame.sectionSelector() != nullptr);

  auto card1 = ui::addSettingsCollapsibleCard(
      *frame.contentBody(),
      {
          .scopeKey = "appearance:theme",
          .groupId = "palette",
          .title = "Palette",
          .glyph = "palette",
          .expanded = disclosure.isExpanded("appearance:theme", "palette"),
      }
  );
  auto card2 = ui::addSettingsCollapsibleCard(
      *frame.contentBody(),
      {
          .scopeKey = "appearance:theme",
          .groupId = "surface",
          .title = "Surface",
          .glyph = "layers-subtract",
          .expanded = disclosure.isExpanded("appearance:theme", "surface"),
      }
  );
  TEST_CHECK(card1.body->visible());
  TEST_CHECK(card2.body->visible());

  for (int i = 0; i < 20; ++i) {
    ui::makeSettingsRow(
        *card2.body,
        {
            .title = "Option " + std::to_string(i),
            .control = ui::makeSettingsToggle({.label = "", .checked = false}),
        }
    );
  }

  root->setSize(900.0F, 500.0F);
  root->layout(renderer);
  card1.syncHeaderHitArea();
  card2.syncHeaderHitArea();
  TEST_CHECK(card1.headerHitArea->width() > 100.0F);

  // Switch section via Segmented.
  dispatcher.setSceneRoot(root.get());
  float sx = 0.0F;
  float sy = 0.0F;
  Node::absolutePosition(frame.sectionSelector(), sx, sy);
  const float segW = frame.sectionSelector()->width();
  dispatcher.pointerMotion(sx + segW - 12.0F, sy + 12.0F, 1);
  dispatcher.pointerButton(sx + segW - 12.0F, sy + 12.0F, BTN_LEFT, true, 2, 10, false);
  dispatcher.pointerButton(sx + segW - 12.0F, sy + 12.0F, BTN_LEFT, false, 3, 11, false);
  TEST_CHECK(selectedSec == "transparency");

  // Verify submenu 16px indentation and smaller regular-weight typography.
  TEST_CHECK(frame.sidebarNav()->gap() == ui::kSidebarGroupGap);
  const auto& firstSection = frame.sidebarNav()->children().front();
  const auto* sectionBody = static_cast<const Flex*>(firstSection->children().back().get());
  TEST_CHECK(sectionBody->paddingLeft() == ui::kSidebarSubmenuIndent);
  const auto* firstItem = static_cast<const Button*>(sectionBody->children().front().get());
  TEST_CHECK(firstItem->label()->fontSize() == Style::fontSizeCaption);
  TEST_CHECK(firstItem->label()->font().weight == FontWeight::Normal);
  TEST_CHECK(!firstItem->hasBackgroundFill());
  TEST_CHECK(firstItem->label()->color() == colorForRole(ColorRole::Primary));
  TEST_CHECK(firstItem->glyph() != nullptr);
  auto* firstItemMutable = static_cast<Button*>(sectionBody->children().front().get());
  firstItemMutable->setHoveredVisual(true);
  TEST_CHECK(firstItemMutable->hasBackgroundFill());
  TEST_CHECK(firstItemMutable->label()->color() == colorForRole(ColorRole::Primary));
  firstItemMutable->setHoveredVisual(false);
  TEST_CHECK(!firstItemMutable->hasBackgroundFill());

  // Verify nested indented item inside setSidebarGroups gets extra 16px indent.
  const auto& secondSection = frame.sidebarNav()->children().back();
  const auto* secondBody = static_cast<const Flex*>(secondSection->children().back().get());
  const auto* nestedWrapper = static_cast<const Flex*>(secondBody->children().back().get());
  TEST_CHECK(nestedWrapper->paddingLeft() == ui::kSidebarSubmenuIndent);

  // Verify resizable sidebar via SettingsFrame::handlePointer.
  float divX = 0.0F;
  float divY = 0.0F;
  Node::absolutePosition(frame.sidebarDivider().node(), divX, divY);
  TEST_CHECK(frame.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 20, .button = BTN_LEFT, .pressed = true},
      divX + 1.0F,
      divY + 50.0F
  ));
  TEST_CHECK(frame.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Motion, .time = 25},
      divX + 41.0F,
      divY + 50.0F
  ));
  TEST_CHECK(frame.handlePointer(
      PointerEvent{.type = PointerEvent::Type::Button, .time = 30, .button = BTN_LEFT, .pressed = false},
      divX + 41.0F,
      divY + 50.0F
  ));
  TEST_CHECK(std::abs(frame.sidebarWidth() - (ui::kSettingsSidebarDefaultWidth + 40.0F)) <= 1.0F);

  frame.detach();
  return 0;
}
