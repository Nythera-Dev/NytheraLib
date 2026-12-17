#include "core/files/resource_paths.h"
#include "i18n/i18n_service.h"
#include "picker_test_renderer.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "test_isolation.h"
#include "ui/controls/button.h"
#include "ui/controls/glyph_picker.h"
#include "ui/controls/icon_picker.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/controls/scroll_view.h"
#include "ui/controls/select.h"
#include "ui/controls/virtual_grid_view.h"
#include "ui/scroll_into_view.h"
#include "ui/style.h"

#include <cmath>
#include <linux/input-event-codes.h>
#include <vector>

namespace {
  template <class T> void collectControls(Node& root, std::vector<T*>& out) {
    if (auto* result = dynamic_cast<T*>(&root))
      out.push_back(result);
    for (const auto& child : root.children())
      collectControls(*child, out);
  }
  template <class T> T* findControl(Node& root) {
    std::vector<T*> out;
    collectControls(root, out);
    return out.empty() ? nullptr : out.front();
  }
  bool hasTooltip(Node& node, std::string_view name) {
    if (auto* area = dynamic_cast<InputArea*>(&node)) {
      auto content = area->tooltipContent();
      if (auto* text = std::get_if<std::string>(&content); text && *text == name)
        return true;
    }
    for (const auto& child : node.children())
      if (hasTooltip(*child, name))
        return true;
    return false;
  }

  Button* buttonNamed(Node& node, std::string_view name) {
    if (auto* button = dynamic_cast<Button*>(&node);
        button && button->label() && button->label()->text() == name)
      return button;
    for (const auto& child : node.children())
      if (auto* found = buttonNamed(*child, name))
        return found;
    return nullptr;
  }
  void click(InputDispatcher& dispatcher, Button& button) {
    float x = 0, y = 0;
    Node::absolutePosition(&button, x, y);
    x += button.width() / 2;
    y += button.height() / 2;
    dispatcher.pointerEnter(x, y, 1);
    TEST_CHECK(dispatcher.pointerButton(x, y, BTN_LEFT, true, 2, 10, false));
    TEST_CHECK(dispatcher.pointerButton(x, y, BTN_LEFT, false, 3, 20, false));
  }

  void glyphs(Renderer& renderer) {
    Style::setEmbeddedControls(false);
    GlyphPicker picker(1.0F);
    std::optional<GlyphPickerResult> applied;
    bool cancelled = false;
    picker.setOnApply([&](const GlyphPickerResult& result) { applied = result; });
    picker.setOnCancel([&] { cancelled = true; });
    picker.setTitle("Choose a glyph");
    picker.setInitialGlyph("folder");
    picker.arrange(renderer, {0, 0, 540, 540});
    auto* grid = findControl<VirtualGridView>(picker);
    TEST_CHECK(grid && grid->height() > 0);
    TEST_CHECK(picker.currentResult() && picker.currentResult()->name == "folder");
    const auto codepoint = picker.currentResult()->codepoint;
    TEST_CHECK(codepoint != 0);
    auto* input = findControl<Input>(picker);
    TEST_CHECK(input && picker.initialFocusArea() == input->inputArea());
    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(&picker);
    auto* apply = buttonNamed(picker, "Apply");
    auto* cancel = buttonNamed(picker, "Cancel");
    TEST_CHECK(apply && cancel && apply->enabled());
    click(dispatcher, *apply);
    TEST_CHECK(applied && applied->name == "folder" && applied->codepoint == codepoint);
    click(dispatcher, *cancel);
    TEST_CHECK(cancelled);
    dispatcher.setFocus(picker.initialFocusArea());
    dispatcher.keyEvent('f', 'f', 0, true);
    TEST_CHECK(input->value() == "f");
    TEST_CHECK(picker.currentResult() && picker.currentResult()->codepoint == codepoint);
    dispatcher.keyEvent('z', 'z', 0, true);
    TEST_CHECK(!picker.currentResult() && !apply->enabled());
    auto* category = findControl<Select>(picker);
    TEST_CHECK(category && category->selectedIndex() == 0);
    category->setSelectedIndex(1);
    TEST_CHECK(category->selectedIndex() == 1 && !picker.currentResult());
    picker.setEnabled(false);
    TEST_CHECK(!picker.enabled());
    picker.setEnabled(true);
    TEST_CHECK(picker.enabled());
  }
  void icons(Renderer& renderer) {
    Style::setEmbeddedControls(true);
    const std::string name = "folder-a-very-long-name";
    Button apply;
    IconPickerOptions options;
    options.catalogue =
        std::vector<std::string>{"action-example", name, "nythera-fixture-second-folder"};
    options.categories.push_back({"Folders", {name, "nythera-fixture-second-folder"}});
    options.initialCategory = "Folders";
    options.iconPacks.push_back({"PackA", {"action-example", name}});
    options.iconPacks.push_back({"PackB", {"nythera-fixture-second-folder"}});
    options.initialSelection = IconPickerSelection{IconPickerSelection::Kind::ThemedName, name};
    options.onBrowse = [] {};
    options.onRestoreDefault = [] {};
    Flex host;
    host.setDirection(FlexDirection::Vertical);
    host.setAlign(FlexAlign::Stretch);
    auto& picker = *static_cast<IconPicker*>(
        host.addChild(std::make_unique<IconPicker>(1.0F, std::move(options)))
    );
    auto footer = std::make_unique<Button>();
    footer->setControlHeight(32);
    host.addChild(std::move(footer));

    picker.bindApplyButton(apply);
    LayoutConstraints constraints;
    constraints.setExactWidth(560);
    (void)host.measure(renderer, constraints);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(picker.height() >= 380 && picker.height() <= host.children().back()->y());
    TEST_CHECK(!buttonNamed(picker, "Cancel") && !buttonNamed(picker, "Apply"));
    TEST_CHECK(buttonNamed(picker, "Browse image…") && buttonNamed(picker, "Restore Default"));
    auto* grid = findControl<VirtualGridView>(picker);
    std::vector<Select*> selects;
    collectControls(picker, selects);
    TEST_CHECK(selects.size() == 2);
    auto* category = selects[0];
    auto* pack = selects[1];
    auto* input = findControl<Input>(picker);
    TEST_CHECK(input && picker.initialFocusArea() == input->inputArea());
    TEST_CHECK(category && category->selectedIndex() == 0);
    TEST_CHECK(pack && pack->selectedIndex() == 0);
    TEST_CHECK(grid && grid->selectedIndex() == 0 && apply.enabled());
    TEST_CHECK(grid->height() > 0 && grid->y() + grid->height() <= picker.children().back()->y());
    TEST_CHECK(hasTooltip(*grid, name));
    pack->setSelectedIndex(2);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(!hasTooltip(*grid, name) && hasTooltip(*grid, "nythera-fixture-second-folder"));
    TEST_CHECK(!grid->selectedIndex());
    TEST_CHECK(picker.currentSelection() && picker.currentSelection()->value == name);
    pack->setSelectedIndex(1);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(hasTooltip(*grid, name) && !hasTooltip(*grid, "nythera-fixture-second-folder"));
    TEST_CHECK(grid->selectedIndex() == 0);
    category->setSelectedIndex(1);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(hasTooltip(*grid, "action-example") && hasTooltip(*grid, name));
    TEST_CHECK(grid->selectedIndex() == 1);
    InputDispatcher filterDispatcher;
    filterDispatcher.setSceneRoot(&picker);
    filterDispatcher.setFocus(input->inputArea());
    filterDispatcher.keyEvent('a', 'a', 0, true);
    filterDispatcher.keyEvent('c', 'c', 0, true);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(hasTooltip(*grid, "action-example") && !hasTooltip(*grid, name));
    TEST_CHECK(!grid->selectedIndex());
    category->setSelectedIndex(0);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(!hasTooltip(*grid, "action-example") && !hasTooltip(*grid, name));
    filterDispatcher.keyEvent(0xFF08, 0, 0, true);
    filterDispatcher.keyEvent(0xFF08, 0, 0, true);
    pack->setSelectedIndex(0);
    host.arrange(renderer, {0, 0, 560, 420});
    TEST_CHECK(hasTooltip(*grid, name) && hasTooltip(*grid, "nythera-fixture-second-folder"));
    TEST_CHECK(grid->selectedIndex() == 0);
    category->setSelectedIndex(1);
    TEST_CHECK(grid->selectedIndex() == 1);
    grid->setSelectedIndex(0);
    category->setSelectedIndex(0);
    TEST_CHECK(!grid->selectedIndex() && picker.currentSelection()->value == "action-example");
    category->setSelectedIndex(1);
    TEST_CHECK(grid->selectedIndex() == 0);
    picker.setSelection(IconPickerSelection{IconPickerSelection::Kind::ImagePath, "/example.png"});
    TEST_CHECK(!grid->selectedIndex() && apply.enabled());
    picker.setSelection(std::nullopt);
    TEST_CHECK(!apply.enabled());
  }

  void iconScrollClickAndTooltip(Renderer& renderer) {
    Style::setEmbeddedControls(true);
    std::vector<std::string> names;
    names.reserve(80);
    for (int i = 0; i < 80; ++i) {
      std::string item = "folder-";
      if (i < 10)
        item += '0';
      item += std::to_string(i);
      names.push_back(std::move(item));
    }
    IconPickerOptions options;
    options.catalogue = names;
    options.categories.push_back({"Folders", names});
    options.initialCategory = "Folders";
    IconPicker picker(1.0F, std::move(options));
    picker.arrange(renderer, {0, 0, 560, 420});
    auto* grid = findControl<VirtualGridView>(picker);
    TEST_CHECK(grid != nullptr);

    InputDispatcher dispatcher;
    dispatcher.setFocusChangeCallback([](InputArea*, InputArea* next) {
      if (next == nullptr)
        return;
      if (auto* scroll = findEnclosingScrollView(next))
        scrollNodeIntoScrollView(*scroll, nullptr, *next, Style::spaceSm);
    });
    dispatcher.setSceneRoot(&picker);
    dispatcher.setFocus(picker.initialFocusArea());

    grid->scrollView().setScrollOffset(120.0F);
    picker.arrange(renderer, {0, 0, 560, 420});
    const float scrolledOffset = grid->scrollView().scrollOffset();
    TEST_CHECK(scrolledOffset > 100.0F);

    float gx = 0.0F;
    float gy = 0.0F;
    Node::absolutePosition(grid, gx, gy);
    const float clickX = gx + 34.0F;
    const float clickY = gy + 50.0F;
    const auto expectedIndex = grid->indexAtSurface(clickX, clickY);
    TEST_CHECK(expectedIndex.has_value() && *expectedIndex >= 4);

    dispatcher.pointerEnter(clickX, clickY, 1);
    dispatcher.syncPointerHover();
    auto* hovered = dispatcher.hoveredArea();
    TEST_CHECK(hovered != nullptr);
    const auto tooltipBefore = hovered->tooltipContent();
    const auto* tooltipTextBefore = std::get_if<std::string>(&tooltipBefore);
    TEST_CHECK(tooltipTextBefore && *tooltipTextBefore == names[*expectedIndex]);

    TEST_CHECK(dispatcher.pointerButton(clickX, clickY, BTN_LEFT, true, 2, 10, false));
    TEST_CHECK(dispatcher.pointerButton(clickX, clickY, BTN_LEFT, false, 3, 20, false));
    TEST_CHECK(std::abs(grid->scrollView().scrollOffset() - scrolledOffset) < 0.5F);
    TEST_CHECK(picker.currentSelection().has_value());
    TEST_CHECK(picker.currentSelection()->value == names[*expectedIndex]);

    grid->scrollView().setScrollOffset(scrolledOffset + 72.0F);
    picker.arrange(renderer, {0, 0, 560, 420});
    dispatcher.syncPointerHover();
    const auto scrolledIndex = grid->indexAtSurface(clickX, clickY);
    TEST_CHECK(scrolledIndex.has_value() && *scrolledIndex != *expectedIndex);
    auto* hoveredAfterScroll = dispatcher.hoveredArea();
    TEST_CHECK(hoveredAfterScroll != nullptr);
    const auto tooltipAfter = hoveredAfterScroll->tooltipContent();
    const auto* tooltipTextAfter = std::get_if<std::string>(&tooltipAfter);
    TEST_CHECK(tooltipTextAfter && *tooltipTextAfter == names[*scrolledIndex]);
  }
} // namespace
int main() {
  return nythera::test::runTest([] {
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-picker-test"});
    i18n::Service::instance().init("en", paths::sharedAssetPath("translations"), {});
    nythera::test::PickerTestRenderer renderer;
    glyphs(renderer);
    icons(renderer);
    iconScrollClickAndTooltip(renderer);
  });
}
