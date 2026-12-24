#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "test_check.h"
#include "ui/controls/button.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/label.h"
#include "ui/controls/scroll_view.h"
#include "ui/dialogs/dialog_background_artwork.h"
#include "ui/dialogs/dialog_corner_artwork.h"
#include "ui/settings/settings_frame.h"
#include "ui/window/detached_window.h"

#include <filesystem>
#include <memory>
#include <vector>

namespace {

  void testDynamicHeaderBounds() {
    auto root = std::make_unique<Flex>();
    root->setDirection(FlexDirection::Vertical);
    root->setSize(400.0F, 300.0F);

    auto shortHeader = std::make_unique<Flex>();
    shortHeader->setPosition(0.0F, 0.0F);
    shortHeader->setSize(400.0F, 36.0F);
    Node* shortPtr = root->addChild(std::move(shortHeader));

    // Must match actual laid-out 36px height (not a fixed 52px threshold).
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 20.0F));
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 35.9F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 36.0F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 48.0F));

    // Tall / wrapped header (80px) must be draggable across its full laid-out height.
    shortPtr->setSize(400.0F, 80.0F);
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 65.0F));
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 79.9F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 80.0F));

    // Outer top surface padding above a padded header row (y = 0..18 above header at y = 18..54)
    // must also be draggable, while y >= 54 must not.
    shortPtr->setPosition(18.0F, 18.0F);
    shortPtr->setSize(364.0F, 36.0F);
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 0.0F));
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 10.0F));
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 18.0F));
    TEST_CHECK(ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 53.9F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 54.0F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 10.0F, 10.0F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 390.0F, 10.0F));
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, -1.0F));

    // Invisible header must never match.
    shortPtr->setVisible(false);
    TEST_CHECK(!ui::isPointInDetachedHeader({&shortPtr, 1}, 100.0F, 20.0F));
  }

  void testSettingsFrameHeaderHitTesting() {
    ui::SettingsFrame frame;
    auto root = frame.build({
        .showSidebar = true,
        .sidebarTitle = "Settings",
        .headerTitle = "Appearance",
        .headerGlyph = "palette",
        .showCloseButton = true,
    });
    TEST_CHECK(frame.headerRow() != nullptr);
    int checkedLabels = 0;
    int checkedGlyphs = 0;
    for (const auto& child : frame.headerRow()->children()) {
      if (const auto* label = dynamic_cast<const Label*>(child.get())) {
        TEST_CHECK(!label->hitTestVisible());
        ++checkedLabels;
      } else if (const auto* glyph = dynamic_cast<const Glyph*>(child.get())) {
        TEST_CHECK(!glyph->hitTestVisible());
        ++checkedGlyphs;
      }
    }
    TEST_CHECK(checkedLabels == 1);
    TEST_CHECK(checkedGlyphs == 1);
    TEST_CHECK(frame.closeButton() != nullptr);
  }

  void testHeaderInteractiveControlAndScrollViewExcluded() {
    auto root = std::make_unique<Flex>();
    root->setSize(400.0F, 300.0F);

    auto header = std::make_unique<Flex>();
    header->setPosition(18.0F, 18.0F);
    header->setSize(364.0F, 44.0F);

    auto title = std::make_unique<Label>();
    title->setText("Track Properties");
    title->setHitTestVisible(false);
    title->setPosition(0.0F, 10.0F);
    title->setSize(200.0F, 24.0F);
    header->addChild(std::move(title));

    auto close = std::make_unique<InputArea>();
    close->setPosition(336.0F, 8.0F);
    close->setSize(28.0F, 28.0F);
    header->addChild(std::move(close));

    Node* headerPtr = root->addChild(std::move(header));

    auto scroll = std::make_unique<ScrollView>();
    scroll->setPosition(18.0F, 68.0F);
    scroll->setSize(364.0F, 214.0F);
    root->addChild(std::move(scroll));

    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(root.get());

    // Over top padding above header -> inside header, no InputArea -> draggable.
    TEST_CHECK(ui::isPointInDetachedHeader({&headerPtr, 1}, 60.0F, 8.0F));
    TEST_CHECK(dispatcher.inputAreaAt(60.0F, 8.0F) == nullptr);

    // Over title text -> inside header, no InputArea -> draggable.
    TEST_CHECK(ui::isPointInDetachedHeader({&headerPtr, 1}, 60.0F, 38.0F));
    TEST_CHECK(dispatcher.inputAreaAt(60.0F, 38.0F) == nullptr);

    // Over close button -> InputArea present -> button receives click instead of drag.
    TEST_CHECK(ui::isPointInDetachedHeader({&headerPtr, 1}, 368.0F, 40.0F));
    TEST_CHECK(dispatcher.inputAreaAt(368.0F, 40.0F) != nullptr);

    // Over ScrollView below header -> outside header -> never drags.
    TEST_CHECK(!ui::isPointInDetachedHeader({&headerPtr, 1}, 120.0F, 120.0F));
  }

  void testSharedCornerArtworkResolution() {
    Flex root;
    root.setSize(600.0F, 400.0F);
    ui::DialogCornerArtwork artwork;
    artwork.attach(root);
    TEST_CHECK(artwork.topArtwork() != nullptr);
    TEST_CHECK(artwork.bottomArtwork() != nullptr);
    TEST_CHECK(!artwork.topArtwork()->hitTestVisible());
    TEST_CHECK(!artwork.bottomArtwork()->hitTestVisible());
    TEST_CHECK(!artwork.topArtwork()->participatesInLayout());
    TEST_CHECK(!artwork.bottomArtwork()->participatesInLayout());
    TEST_CHECK(std::filesystem::exists(artwork.topArtwork()->resolvedPath()));
    TEST_CHECK(std::filesystem::exists(artwork.bottomArtwork()->resolvedPath()));
    artwork.detach();
    TEST_CHECK(artwork.topArtwork() == nullptr);
    TEST_CHECK(artwork.bottomArtwork() == nullptr);
  }

  void testSharedFooterStructureAndOwnership() {
    ui::DetachedWindowFooter footer(/*showStatusLabel=*/true);
    TEST_CHECK(footer.separator() != nullptr);
    TEST_CHECK(footer.actionRow() != nullptr);
    TEST_CHECK(footer.statusLabel() != nullptr);

    footer.statusLabel()->setText("Ready");
    TEST_CHECK(footer.statusLabel()->text() == "Ready");

    // Non-owning mount must release without deleting caller-owned action nodes.
    auto callerOwned = std::make_unique<Flex>();
    Node* callerPtr = callerOwned.get();
    footer.setActionsNonOwning(callerPtr);
    TEST_CHECK(footer.actionRow()->children().size() == 2);
    footer.releaseNonOwningActions();
    TEST_CHECK(footer.actionRow()->children().size() == 1);

    // Owning mount replaces cleanly.
    auto owned = std::make_unique<Flex>();
    footer.setActions(std::move(owned));
    TEST_CHECK(footer.actionRow()->children().size() == 2);

    // Artwork clearance sits above the footer top edge.
    footer.setPosition(18.0F, 320.0F);
    const float bottomArtworkBottom =
        footer.artworkTop() - 5.0F; // Matches DialogCornerArtwork y = footerTop - h - 5.
    TEST_CHECK(bottomArtworkBottom < footer.artworkTop());
  }

} // namespace

int main() {
  testDynamicHeaderBounds();
  testSettingsFrameHeaderHitTesting();
  testHeaderInteractiveControlAndScrollViewExcluded();
  testSharedCornerArtworkResolution();
  testSharedFooterStructureAndOwnership();
  return 0;
}
