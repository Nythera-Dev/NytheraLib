#include "render/animation/animation_manager.h"
#include "render/animation/motion_service.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/glyph_node.h"
#include "render/scene/input_area.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/rect_node.h"
#include "test_check.h"
#include "ui/controls/action_reveal.h"
#include "ui/controls/application_menu_bar.h"
#include "ui/controls/box.h"
#include "ui/controls/button.h"
#include "ui/controls/glyph.h"
#include "ui/controls/input.h"
#include "ui/controls/joined_action_row.h"
#include "ui/controls/label.h"
#include "ui/controls/segmented.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "wayland/wayland_connection.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <linux/input-event-codes.h>
#include <print>
#include <string_view>
#include <thread>
#include <vector>

namespace {

  class StubRenderer final : public Renderer {
  public:
    // Fixed-advance shaping, so a wrap budget maps to an exact character count and the
    // resulting line count is predictable.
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
      constexpr float kAdvance = 10.0F;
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
      return TextMetrics{
          .width = 18.0F,
          .left = 1.5F,
          .right = 19.5F,
          .top = -15.0F,
          .bottom = 3.0F,
          .inkTop = -15.0F,
          .inkBottom = 3.0F,
          .inkLeft = 1.5F,
          .inkRight = 19.5F,
      };
    }

    TextureManager& textureManager() override { std::abort(); }
    void setRenderScale(float scale) noexcept { m_scale = scale; }
    [[nodiscard]] float renderScale() const noexcept override { return m_scale; }

  private:
    float m_scale = 1.0F;
  };

  bool near(float actual, float expected) { return std::abs(actual - expected) < 0.001F; }

  bool checkToolbarReveal(StubRenderer& renderer) {
    constexpr float toolbarWidth = 400.0F;
    constexpr float gap = 2.0F;
    constexpr float refreshWidth = 32.0F;
    constexpr float controlsWidth = 96.0F + 32.0F + 32.0F + 3.0F * gap;
    AnimationManager animations;
    Flex toolbar;
    toolbar.setGap(gap);
    auto* address = toolbar.addChild(std::make_unique<Flex>());
    address->setFlexGrow(1.0F);
    const auto fixedControl = [](float width) {
      auto control = std::make_unique<Node>();
      control->setSize(width, 32.0F);
      return control;
    };
    auto* refresh = toolbar.addChild(fixedControl(refreshWidth));
    auto fileControls = std::make_unique<Flex>();
    fileControls->setGap(gap);
    fileControls->setPadding(0.0F, 0.0F, 0.0F, gap);
    fileControls->addChild(fixedControl(96.0F));
    fileControls->addChild(fixedControl(32.0F));
    fileControls->addChild(fixedControl(32.0F));
    auto* group = static_cast<ActionReveal*>(
        toolbar.addChild(std::make_unique<ActionReveal>(std::move(fileControls), true))
    );
    toolbar.setChildGapExcluded(group, true);
    toolbar.setAnimationManager(&animations);
    const Node& viewport = *group->children().front();
    const Node& controls = *viewport.children().front();
    const auto arrange = [&] { toolbar.arrange(renderer, {0.0F, 0.0F, toolbarWidth, 32.0F}); };
    const auto refreshRight = [&] { return refresh->x() + refresh->width(); };
    const auto noScaleOrFade = [&] {
      return near(viewport.opacity(), 1.0F)
          && near(viewport.scaleX(), 1.0F)
          && near(viewport.scaleY(), 1.0F);
    };
    const float expandedAddress = toolbarWidth - gap - refreshWidth;
    const auto animate = [&](bool reveal) {
      group->setRevealed(reveal);
      bool consistent = true;
      bool sawIntermediateFrame = false;
      float previousAddressWidth = address->width();
      float previousRefreshRight = refreshRight();
      while (animations.hasActive()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
        animations.tick(0.0F);
        arrange();
        const float slotWidth = controlsWidth * group->progress();
        consistent = consistent
            && refresh->visible()
            && near(refresh->width(), refreshWidth)
            && near(address->width(), expandedAddress - slotWidth)
            && std::abs(refreshRight() - (toolbarWidth - slotWidth)) <= 0.501F;
        if (reveal)
          consistent = consistent
              && address->width() <= previousAddressWidth
              && refreshRight() <= previousRefreshRight;
        else
          consistent = consistent
              && address->width() >= previousAddressWidth
              && refreshRight() >= previousRefreshRight;
        previousAddressWidth = address->width();
        previousRefreshRight = refreshRight();
        if (group->progress() > 0.05F && group->progress() < 0.95F) {
          sawIntermediateFrame = true;
          consistent = consistent
              && viewport.clipChildren()
              && near(viewport.width(), slotWidth)
              && near(controls.width(), controlsWidth)
              && noScaleOrFade()
              && !group->hitTestVisible()
              && group->excludeSubtreeFromTabOrder();
        }
      }
      return consistent && sawIntermediateFrame;
    };

    arrange();
    const bool retracts = animate(false);
    const bool collapsesFully = !group->visible()
        && near(address->width(), expandedAddress)
        && near(refreshRight(), toolbarWidth);
    const bool reveals = animate(true);
    const bool restoresLayout = group->hitTestVisible()
        && !viewport.clipChildren()
        && near(address->width(), expandedAddress - controlsWidth)
        && near(refreshRight(), toolbarWidth - controlsWidth);

    if (retracts && collapsesFully && reveals && restoresLayout)
      return true;
    std::println(
        stderr,
        "button_layout_test: toolbar slide failed (retract {}, collapsed {}, reveal {}, restored "
        "{})",
        retracts,
        collapsesFully,
        reveals,
        restoresLayout
    );
    return false;
  }

  bool checkForegroundHover() {
    Button button;
    button.setVariant(ButtonVariant::Ghost);
    button.setText("Copy");
    InputDispatcher dispatcher;
    dispatcher.setSceneRoot(&button);
    const auto matches = [&button](ColorRole role, bool filled, std::string_view state) {
      if (button.label()->color() == colorForRole(role) && button.hasBackgroundFill() == filled)
        return true;
      std::println(stderr, "button_layout_test: incorrect foreground or fill for {}", state);
      return false;
    };

    button.setHoveredVisual(true);
    if (!matches(ColorRole::OnHover, true, "default Ghost hover"))
      return false;
    button.useForegroundHover();
    if (!matches(ColorRole::Primary, false, "foreground hover"))
      return false;
    dispatcher.setFocus(button.inputArea());
    if (!matches(ColorRole::Primary, false, "input focus while hovered"))
      return false;
    dispatcher.setFocus(nullptr);
    button.setKeyboardFocusHint(true);
    if (!matches(ColorRole::OnSecondary, true, "roving keyboard focus while hovered"))
      return false;
    button.setKeyboardFocusHint(false);
    button.setSelected(true);
    if (!matches(ColorRole::OnPrimary, true, "selection while hovered"))
      return false;
    button.setSelected(false);
    button.setPressedVisual(true);
    if (!matches(ColorRole::Primary, false, "press while hovered"))
      return false;
    button.setPressedVisual(false);
    button.setHoveredVisual(false);
    return matches(ColorRole::OnSurface, false, "after pointer leaves");
  }

} // namespace

int main() {
  if (!checkForegroundHover())
    return 1;

  StubRenderer renderer;
  if (!checkToolbarReveal(renderer))
    return 1;

  Button button;
  button.setGlyph("home");
  button.setGlyphSize(21.0F);
  button.setContentAlign(ButtonContentAlign::Center);
  button.setPadding(4.0F);
  button.setSize(32.0F, 32.0F);
  button.layout(renderer);

  const Glyph* glyph = button.glyph();
  if (glyph == nullptr) {
    std::println(stderr, "button_layout_test: glyph was not created");
    return 1;
  }

  const float glyphCenterX = glyph->x() + glyph->width() * 0.5F;
  const float glyphCenterY = glyph->y() + glyph->height() * 0.5F;
  const float buttonCenterX = button.width() * 0.5F;
  const float buttonCenterY = button.height() * 0.5F;

  if (!near(glyphCenterX, buttonCenterX) || !near(glyphCenterY, buttonCenterY)) {
    std::println(
        stderr,
        "button_layout_test: centered glyph mismatch: glyph center=({}, {}), button center=({}, "
        "{})",
        glyphCenterX,
        glyphCenterY,
        buttonCenterX,
        buttonCenterY
    );
    return 1;
  }

  if (!near(glyph->x(), 5.5F) || !near(glyph->y(), 5.5F)) {
    std::println(
        stderr,
        "button_layout_test: expected a 21px glyph in a 32px button at (5.5, 5.5), got ({}, {})",
        glyph->x(),
        glyph->y()
    );
    return 1;
  }

  // A button stretched narrower than its text keeps the label on one line and hands it a
  // budget derived from the assigned box, rather than wrapping inside a fixed-height row.
  Button stretched;
  stretched.setText("a segmented label");
  stretched.setPadding(6.0F);
  stretched.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 90.0F, .height = 30.0F});

  const Label* stretchedLabel = stretched.label();
  if (stretchedLabel == nullptr) {
    std::println(stderr, "button_layout_test: stretched button has no label");
    return 1;
  }
  if (!near(stretchedLabel->maxWidth(), 78.0F)) {
    std::println(
        stderr,
        "button_layout_test: expected a 78px label budget in a 90px button, got {}",
        stretchedLabel->maxWidth()
    );
    return 1;
  }
  if (stretchedLabel->ellipsize() != TextEllipsize::End) {
    std::println(stderr, "button_layout_test: stretched label does not ellipsize");
    return 1;
  }
  if (stretchedLabel->height() > Style::fontSizeBody * 1.5F) {
    std::println(
        stderr,
        "button_layout_test: stretched label wrapped instead of ellipsizing (height {})",
        stretchedLabel->height()
    );
    return 1;
  }

  // An unconstrained button must not inherit a budget and must not clip its own text.
  Button intrinsic;
  intrinsic.setText("fits");
  intrinsic.setPadding(6.0F);
  intrinsic.layout(renderer);
  const Label* intrinsicLabel = intrinsic.label();
  if (intrinsicLabel == nullptr || !near(intrinsicLabel->maxWidth(), 0.0F)) {
    std::println(stderr, "button_layout_test: unconstrained button capped its label");
    return 1;
  }

  // A glyph stacked above the label (control-center tiles) leaves the full inner width to the
  // label; only a glyph beside it takes a share.
  Button stacked;
  stacked.setGlyph("home");
  stacked.setGlyphSize(21.0F);
  stacked.setText("Bluetooth");
  stacked.setPadding(6.0F);
  stacked.setDirection(FlexDirection::Vertical);
  stacked.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 90.0F, .height = 60.0F});
  if (stacked.label() == nullptr || !near(stacked.label()->maxWidth(), 78.0F)) {
    std::println(
        stderr,
        "button_layout_test: stacked glyph stole label width, budget {}",
        stacked.label() == nullptr ? -1.0F : stacked.label()->maxWidth()
    );
    return 1;
  }

  Button beside;
  beside.setGlyph("home");
  beside.setGlyphSize(21.0F);
  beside.setText("Bluetooth");
  beside.setPadding(6.0F);
  beside.arrange(renderer, LayoutRect{.x = 0.0F, .y = 0.0F, .width = 90.0F, .height = 30.0F});
  if (beside.label() == nullptr || beside.glyph() == nullptr) {
    std::println(stderr, "button_layout_test: row button missing label or glyph");
    return 1;
  }
  const float besideExpected = std::ceil(78.0F - (beside.glyph()->width() + beside.gap()));
  if (!near(beside.label()->maxWidth(), besideExpected)) {
    std::println(
        stderr,
        "button_layout_test: expected a {}px budget beside a glyph, got {}",
        besideExpected,
        beside.label()->maxWidth()
    );
    return 1;
  }

  // Places uses a stretching column: the hit box and background must cover
  // the icon, label, padding and remaining row width together.
  Flex places;
  places.setDirection(FlexDirection::Vertical);
  places.setAlign(FlexAlign::Stretch);
  auto place = std::make_unique<Button>();
  place->setText("Home");
  place->setGlyph("home");
  place->setOnClick([] {});
  place->setContentAlign(ButtonContentAlign::Start);
  place->setControlHeight(32.0F);
  place->setFocusHighlightEnabled(false);
  auto palette = Button::defaultPalette(ButtonVariant::Ghost);
  palette.normal.bg = fixedColorSpec(rgba(0.1F, 0.2F, 0.3F, 1.0F));
  palette.hover.bg = fixedColorSpec(rgba(0.5F, 0.6F, 0.7F, 1.0F));
  place->setCustomPalette(palette);
  Button* row = static_cast<Button*>(places.addChild(std::move(place)));
  places.arrange(renderer, {.width = 220.0F, .height = 80.0F});
  if (!near(row->width(), 220.0F)
      || !near(row->inputArea()->width(), row->width())
      || !row->inputArea()->containsScenePoint(210.0F, 16.0F))
    return 1;
  row->inputArea()->dispatchFocusGain();
  row->inputArea()->dispatchPress(20.0F, 16.0F, BTN_LEFT, true);
  row->inputArea()->dispatchCancel();
  for (const auto& child : row->children()) {
    if (auto* rect = dynamic_cast<RectNode*>(child.get()); rect
        && (!near(rect->width(), row->width())
            || rect->style().fill != resolveColorSpec(palette.normal.bg)))
      return 1;
  }

  // Stage 1: Button::setOnMiddleClick coexists with left and right click handlers.
  Button multiButton;
  int leftClicks = 0;
  int middleClicks = 0;
  int rightClicks = 0;
  multiButton.setText("Tab");
  multiButton.setOnClick([&] { ++leftClicks; });
  multiButton.setOnMiddleClick([&] { ++middleClicks; });
  multiButton.setOnRightClickWithPointer([&](float, float, std::uint32_t, std::uint32_t) {
    ++rightClicks;
  });
  multiButton.setSize(80.0F, 32.0F);
  multiButton.layout(renderer);
  auto* multiArea = multiButton.inputArea();
  if (multiArea == nullptr
      || !multiArea->acceptsButton(BTN_LEFT)
      || !multiArea->acceptsButton(BTN_MIDDLE)
      || !multiArea->acceptsButton(BTN_RIGHT)) {
    std::println(
        stderr,
        "button_layout_test: multi-button did not accept left/middle/right buttons"
    );
    return 1;
  }
  multiArea->dispatchEnter(10.0F, 10.0F);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_LEFT, true);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_LEFT, false);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_MIDDLE, true);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_MIDDLE, false);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_RIGHT, true);
  multiArea->dispatchPress(10.0F, 10.0F, BTN_RIGHT, false);
  if (leftClicks != 1 || middleClicks != 1 || rightClicks != 1) {
    std::println(
        stderr,
        "button_layout_test: expected 1/1/1 clicks, got {}/{}/{}",
        leftClicks,
        middleClicks,
        rightClicks
    );
    return 1;
  }

  {
    AnimationManager clock;
    Segmented tabs;
    tabs.setAnimationManager(&clock);
    tabs.addOption("A");
    tabs.addOption("Much wider");
    auto arrange = [&] { tabs.arrange(renderer, {0, 0, 320, 32}); };
    arrange();
    Box* pill = nullptr;
    for (const auto& child : tabs.children())
      if (auto* box = dynamic_cast<Box*>(child.get()); box && !box->participatesInLayout())
        pill = box;
    TEST_CHECK(pill && !pill->hitTestVisible() && pill->width() > 0);
    const float start = pill->x(), narrow = pill->width();
    tabs.setSelectedIndex(1);
    arrange();
    TEST_CHECK(clock.hasActive() && pill->x() == start);
    std::this_thread::sleep_for(std::chrono::milliseconds(35));
    clock.tick(35);
    TEST_CHECK(pill->x() > start && pill->width() > narrow);
    const float mid = pill->x(), midWidth = pill->width();
    tabs.setSelectedIndex(0);
    arrange();
    TEST_CHECK(pill->x() == mid && pill->width() == midWidth);
    std::this_thread::sleep_for(std::chrono::milliseconds(190));
    clock.tick(190);
    TEST_CHECK(near(pill->x(), start) && near(pill->width(), narrow));
    tabs.setFontSize(20);
    tabs.setScale(1.5F);
    arrange();
    TEST_CHECK(clock.hasActive());
    tabs.clearOptions();
    TEST_CHECK(!clock.hasActive() && pill->width() == 0);
  }
  {
    JoinedActionRow row;
    auto save = std::make_unique<Button>();
    auto menu = std::make_unique<Button>();
    auto* first = save.get();
    auto* second = menu.get();
    row.addSplitAction(std::move(save), std::move(menu));
    JoinedActionRow::setActionAvailability(*first, JoinedActionRow::Availability::Disabled);
    TEST_CHECK(!first->enabled() && !second->enabled());
    JoinedActionRow::setActionAvailability(*first, JoinedActionRow::Availability::Hidden);
    auto* slot = dynamic_cast<ActionReveal*>(first->parent()->parent()->parent());
    TEST_CHECK(slot && !slot->visible() && !slot->hitTestVisible());
    JoinedActionRow::setActionAvailability(*first, JoinedActionRow::Availability::Enabled);
    TEST_CHECK(slot->visible() && first->enabled() && second->enabled());
  }
  Button ordinary;
  ordinary.setText("Ordinary");
  ordinary.setHoveredVisual(true);
  if (ordinary.hasBackgroundFill() || ordinary.label()->color() != colorForRole(ColorRole::Primary))
    return 1;
  ordinary.setEnabled(false);
  if (ordinary.hasBackgroundFill()
      || ordinary.label()->color()
          != colorForRole(ColorRole::OnSurface, Style::disabledForegroundAlpha))
    return 1;
  Button primary;
  primary.setText("Accept");
  primary.setVariant(ButtonVariant::Primary);
  primary.layout(renderer);
  const auto* primaryFill = dynamic_cast<const RectNode*>(primary.children().front().get());
  if (!primaryFill
      || primaryFill->style().fill != colorForRole(ColorRole::Primary)
      || primaryFill->style().radius != Radii{primary.height() / 2.0F})
    return 1;

  AnimationManager animations;
  JoinedActionRow actions;
  auto secondary = std::make_unique<Button>();
  secondary->setText("Open With…");
  secondary->setPadding(9.0F, 27.0F);
  secondary->setMinWidth(220.0F);
  auto* secondaryAction = actions.addAction(std::move(secondary));
  auto accept = std::make_unique<Button>();
  accept->setText("Open");
  auto* primaryAction = actions.addAction(std::move(accept), JoinedActionRow::Action::Primary);
  actions.arrange(renderer, {0.0F, 0.0F, 480.0F, Style::controlHeightSm});
  const auto& backing = *actions.children().front();
  const auto& pair = *primaryAction->parent();
  constexpr float actionInset = Style::spaceMd - (Style::actionGlyphSize + Style::spaceXs) / 2.0F;
  if (!near(secondaryAction->width(), secondaryAction->label()->width() + 2.0F * actionInset)
      || !near(primaryAction->x() - secondaryAction->x() - secondaryAction->width(), Style::spaceSm)
      || !near(
          backing.x() + backing.width(),
          pair.x() + primaryAction->x() + primaryAction->width()
      ))
    return 1;
  primaryAction->setVisible(false);
  actions.arrange(renderer, {0.0F, 0.0F, 480.0F, Style::controlHeightSm});
  if (secondaryAction->variant() != ButtonVariant::SingleActionCapsule
      || !secondaryAction->hasBackgroundFill()
      || !near(backing.width(), secondaryAction->width())
      || !near(backing.height(), Style::controlHeightSm)
      || !near(pair.y() + secondaryAction->y(), 0.0F))
    return 1;
  primaryAction->setVisible(true);
  actions.arrange(renderer, {0.0F, 0.0F, 480.0F, Style::controlHeightSm});
  if (secondaryAction->variant() != ButtonVariant::Embedded
      || secondaryAction->hasBackgroundFill()
      || !near(secondaryAction->width(), secondaryAction->label()->width() + 2.0F * actionInset))
    return 1;

  const auto arrangeActions = [&] {
    actions.arrange(renderer, {0.0F, 0.0F, 480.0F, Style::controlHeightSm});
  };
  const float expandedWidth = backing.width();
  JoinedActionRow::setActionAvailability(*secondaryAction, JoinedActionRow::Availability::Disabled);
  arrangeActions();
  if (!secondaryAction->visible()
      || secondaryAction->enabled()
      || !near(backing.width(), expandedWidth)) {
    std::println(stderr, "Disabled action was hidden or removed from row geometry");
    return 1;
  }
  secondaryAction->setEnabled(true);
  JoinedActionRow::setActionAvailability(*secondaryAction, JoinedActionRow::Availability::Hidden);
  arrangeActions();
  const auto& slot = *secondaryAction->parent()->parent();
  const float collapsedWidth = backing.width();
  const float primaryRight = backing.x() + backing.width();
  if (slot.visible()
      || !slot.excludeSubtreeFromTabOrder()
      || !near(collapsedWidth, primaryAction->width())) {
    std::println(
        stderr,
        "Hidden action leaves a footprint: capsule {}, primary {}",
        collapsedWidth,
        primaryAction->width()
    );
    return 1;
  }

  actions.setAnimationManager(&animations);
  auto& motion = MotionService::instance();
  motion.setSpeed(0.25F);
  JoinedActionRow::setActionAvailability(*secondaryAction, JoinedActionRow::Availability::Enabled);
  std::this_thread::sleep_for(std::chrono::milliseconds(Style::animNormal));
  animations.tick(0.0F);
  arrangeActions();
  const float partialWidth = backing.width();
  if (!slot.visible()
      || slot.hitTestVisible()
      || !slot.excludeSubtreeFromTabOrder()
      || partialWidth <= collapsedWidth
      || partialWidth >= expandedWidth
      || std::abs(primaryRight - backing.x() - partialWidth) > 0.5F
      || secondaryAction->variant() != ButtonVariant::Embedded
      || secondaryAction->hasBackgroundFill()
      || primaryAction->variant() != ButtonVariant::PrimaryCapsule) {
    std::println(
        stderr,
        "Incorrect partial reveal: capsule {}, expected between {} and {}, right edge {} vs {}",
        partialWidth,
        collapsedWidth,
        expandedWidth,
        backing.x() + partialWidth,
        primaryRight
    );
    return 1;
  }

  JoinedActionRow::setActionAvailability(*secondaryAction, JoinedActionRow::Availability::Hidden);
  arrangeActions();
  if (!near(backing.width(), partialWidth)) {
    std::println(
        stderr,
        "Reversing the animation jumped from {} to {}",
        partialWidth,
        backing.width()
    );
    return 1;
  }
  motion.setEnabled(false);
  arrangeActions();
  if (slot.visible() || !near(backing.width(), collapsedWidth)) {
    std::println(
        stderr,
        "Reduced motion didn't finish retraction: {} vs {}",
        backing.width(),
        collapsedWidth
    );
    return 1;
  }
  JoinedActionRow::setActionAvailability(*secondaryAction, JoinedActionRow::Availability::Enabled);
  arrangeActions();
  if (!slot.visible()
      || !slot.hitTestVisible()
      || slot.excludeSubtreeFromTabOrder()
      || !near(backing.width(), expandedWidth)) {
    std::println(
        stderr,
        "Reduced motion didn't reveal the action at its original size: {} vs {}",
        backing.width(),
        expandedWidth
    );
    return 1;
  }
  actions.setAnimationManager(nullptr);
  motion.setSpeed(1.0F);
  motion.setEnabled(true);

  for (const auto role :
       {JoinedActionRow::Action::Primary, JoinedActionRow::Action::DestructiveEndCap}) {
    JoinedActionRow closeActions;
    const auto append = [&](std::string_view text, JoinedActionRow::Action action) {
      auto button = std::make_unique<Button>();
      button->setText(text);
      return closeActions.addAction(std::move(button), action);
    };
    const auto* cancel = append("Cancel", JoinedActionRow::Action::Secondary);
    const auto* closeTab = append("Close current tab", JoinedActionRow::Action::Secondary);
    const auto* closeWindow = append("Close entire window", role);
    closeActions.arrange(renderer, {0.0F, 0.0F, 640.0F, Style::controlHeightSm});
    const auto& surface = *closeActions.children().front();
    const auto& finalPair = *closeWindow->parent();
    const auto* fill = dynamic_cast<RectNode*>(closeWindow->children().front().get());
    const auto fillRole =
        role == JoinedActionRow::Action::Primary ? ColorRole::Primary : ColorRole::Error;
    if (closeTab->parent() != &finalPair
        || !fill
        || fill->style().fill != colorForRole(fillRole)
        || fill->style().radius != Radii{Style::controlHeightSm / 2.0F}
        || !near(cancel->x() - surface.x(), Style::spaceMd)
        || !near(finalPair.x() - cancel->x() - cancel->width(), Style::spaceMd)
        || !near(closeWindow->x() - closeTab->x() - closeTab->width(), Style::spaceSm)
        || !near(
            finalPair.x() + closeWindow->x() + closeWindow->width(),
            surface.x() + surface.width()
        )
        || std::ranges::count_if(
               closeActions.children(),
               [&surface](const auto& child) {
                 return child.get() != &surface
                     && child->visible()
                     && !child->participatesInLayout();
               }
           ) != 1) {
      std::println(stderr, "Three-action footer doesn't match the joined capsule geometry");
      return 1;
    }
  }

  // ApplicationMenuBar::switchMenuAtScenePoint
  {
    WaylandConnection wayland;
    AnimationManager menuAnimations;
    Flex appBar;
    ApplicationMenuBar menuBar(wayland, menuAnimations);
    std::optional<std::size_t> openedIndex;
    menuBar.attach(
        appBar,
        Style::controlHeightSm,
        {"File", "Edit", "View"},
        [&](std::size_t index, float, float, bool) { openedIndex = index; }
    );
    menuBar.syncResponsiveWidth(800);
    appBar.arrange(renderer, {0.0F, 0.0F, 800.0F, Style::controlHeightSm});
    if (menuBar.menuCount() != 3) {
      std::println(stderr, "Expected 3 menu items in ApplicationMenuBar");
      return 1;
    }
    const Button* editBtn = menuBar.menuButton(1);
    float editX = 0.0F;
    float editY = 0.0F;
    Node::absolutePosition(editBtn, editX, editY);
    const float centerX = editX + editBtn->width() * 0.5F;
    const float centerY = editY + editBtn->height() * 0.5F;
    if (menuBar.switchMenuAtScenePoint(centerX, centerY) || openedIndex.has_value()) {
      std::println(stderr, "switchMenuAtScenePoint should not fire without an active menu");
      return 1;
    }
    menuBar.setActiveMenu(0);
    if (menuBar.menuAtScenePoint(centerX, centerY) != std::optional<std::size_t>{1}
        || !menuBar.switchMenuAtScenePoint(centerX, centerY)
        || openedIndex != std::optional<std::size_t>{1}) {
      std::println(stderr, "switchMenuAtScenePoint failed to switch from menu 0 to menu 1");
      return 1;
    }
    menuBar.setActiveMenu(1);
    openedIndex.reset();
    if (menuBar.switchMenuAtScenePoint(centerX, centerY) || openedIndex.has_value()) {
      std::println(stderr, "switchMenuAtScenePoint should not re-open the active menu");
      return 1;
    }
    menuBar.syncResponsiveWidth(400);
    if (menuBar.menuAtScenePoint(centerX, centerY).has_value()) {
      std::println(stderr, "Collapsed ApplicationMenuBar should not hit-test menu buttons");
      return 1;
    }
  }

  // Button::useNavigationRow
  {
    Button nav;
    nav.setText("Documents");
    nav.useNavigationRow("folder", true);
    nav.arrange(renderer, {0.0F, 0.0F, 220.0F, Style::controlHeightSm});
    if (nav.variant() != ButtonVariant::Ghost
        || nav.glyph() == nullptr
        || nav.label() == nullptr
        || nav.label()->color() != colorForRole(ColorRole::OnSurfaceVariant)) {
      std::println(stderr, "Muted navigation row did not apply Ghost/OnSurfaceVariant style");
      return 1;
    }
    nav.setSelected(true);
    nav.arrange(renderer, {0.0F, 0.0F, 220.0F, Style::controlHeightSm});
    const auto* bg = dynamic_cast<RectNode*>(nav.children().front().get());
    Color expectedSelectedBg = colorForRole(ColorRole::PrimaryContainer);
    expectedSelectedBg.a *= 0.42F;
    if (bg == nullptr
        || bg->style().fill != expectedSelectedBg
        || nav.label()->color() != rgba(1.0F, 1.0F, 1.0F, 1.0F)) {
      std::println(
          stderr,
          "Selected navigation row did not apply PrimaryContainer(0.42) + white label"
      );
      return 1;
    }
  }
  // Button::useForegroundActiveToggle
  {
    Button toggle;
    toggle.setGlyph("repeat");
    toggle.useForegroundActiveToggle();
    toggle.setSelected(true);
    toggle.arrange(renderer, {0.0F, 0.0F, Style::controlHeightSm, Style::controlHeightSm});
    const auto* toggleGlyph = toggle.glyph() && !toggle.glyph()->children().empty()
        ? dynamic_cast<const GlyphNode*>(toggle.glyph()->children().front().get())
        : nullptr;
    if (toggle.hasBackgroundFill()
        || toggleGlyph == nullptr
        || toggleGlyph->color() != colorForRole(ColorRole::Primary)) {
      std::println(
          stderr,
          "useForegroundActiveToggle did not preserve transparent bg + Primary glyph when selected"
      );
      return 1;
    }
  }

  // Input::doMeasure does not latch onto a wider layout-assigned width
  {
    Input field;
    field.setMinLayoutWidth(280.0F);
    field.setControlHeight(Style::controlHeightSm);
    const auto initial = field.measure(renderer, LayoutConstraints::unconstrained());
    if (std::abs(initial.width - 280.0F) > 0.5F) {
      std::println(stderr, "Input initial measure expected 280px, got {}", initial.width);
      return 1;
    }
    field.arrange(renderer, {0.0F, 0.0F, 520.0F, Style::controlHeightSm});
    const auto afterWide = field.measure(renderer, LayoutConstraints::unconstrained());
    if (std::abs(afterWide.width - 280.0F) > 0.5F) {
      std::println(
          stderr,
          "Input latched onto wide arranged width: expected 280px, got {}",
          afterWide.width
      );
      return 1;
    }
    field.arrange(renderer, {0.0F, 0.0F, 200.0F, Style::controlHeightSm});
    if (std::abs(field.width() - 200.0F) > 0.5F) {
      std::println(stderr, "Input::doLayout overrode arranged width 200px with {}", field.width());
      return 1;
    }
  }

  // Fractional layout centering lands on exact 1.25x buffer pixels (10.4 * 1.25 = 13.0).
  {
    StubRenderer fractionalRenderer;
    fractionalRenderer.setRenderScale(1.25F);

    Flex flex;
    flex.setDirection(FlexDirection::Horizontal);
    flex.setJustify(FlexJustify::Center);
    flex.setAlign(FlexAlign::Center);
    auto* child = static_cast<Box*>(flex.addChild(std::make_unique<Box>()));
    child->setSize(10.0F, 10.0F);
    flex.arrange(
        fractionalRenderer,
        LayoutRect{.x = 0.0F, .y = 0.0F, .width = 31.0F, .height = 31.0F}
    );
    if (!near(child->x(), 10.4F) || !near(child->y(), 10.4F)) {
      std::println(
          stderr,
          "Flex centering expected (10.4, 10.4), got ({}, {})",
          child->x(),
          child->y()
      );
      return 1;
    }

    // Separator's abutting gradient halves split on an exact 1.25x buffer pixel (15.2 * 1.25
    // = 19.0).
    Separator separator;
    separator.setOrientation(SeparatorOrientation::HorizontalRule);
    separator.setThickness(1.0F);
    separator.setSize(31.0F, 1.0F);
    separator.layout(fractionalRenderer);
    if (separator.children().size() != 2U) {
      return 1;
    }
    const Node* startHalf = separator.children()[0].get();
    const Node* endHalf = separator.children()[1].get();
    if (!near(startHalf->width(), 15.2F)
        || !near(endHalf->x(), 15.2F)
        || !near(startHalf->width() + endHalf->width(), 31.0F)) {
      std::println(
          stderr,
          "Separator split expected 15.2 / 31.0, got {} / {}",
          startHalf->width(),
          startHalf->width() + endHalf->width()
      );
      return 1;
    }
  }
  return 0;
}
