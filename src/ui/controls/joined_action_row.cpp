#include "ui/controls/joined_action_row.h"

#include "render/animation/animation_manager.h"
#include "ui/controls/button.h"
#include "ui/controls/separator.h"
#include "ui/palette.h"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <utility>

namespace {
  class ActionReveal final : public Node {
  public:
    ActionReveal(std::unique_ptr<Node> action, float gap, bool revealed) : m_gap(gap) {
      m_viewport = addChild(std::make_unique<Node>());
      m_action = m_viewport->addChild(std::move(action));
      m_revealed = revealed;
      setProgress(revealed ? 1.0F : 0.0F);
    }

    void setRevealed(bool revealed) {
      if (m_revealed == revealed)
        return;
      m_revealed = revealed;
      const float end = revealed ? 1.0F : 0.0F;
      auto* manager = animationManager();
      if (!manager) {
        setProgress(end);
        return;
      }
      manager->cancel(m_animation);
      if (m_progress == end) {
        m_animation = 0;
        setProgress(end);
        return;
      }
      setHitTestVisible(false);
      setExcludeSubtreeFromTabOrder(true);
      m_animation = manager->animate(
          m_progress, end, Style::animNormal, Easing::EaseInOutCubic, [this](float progress) { setProgress(progress); },
          {}, this
      );
      markLayoutDirty();
    }

    void setAnimationManager(AnimationManager* manager) override {
      if (auto* previous = animationManager(); previous && previous != manager) {
        previous->cancel(m_animation);
        m_animation = 0;
        setProgress(m_revealed ? 1.0F : 0.0F);
      }
      Node::setAnimationManager(manager);
    }

    [[nodiscard]] float progress() const { return m_progress; }
    [[nodiscard]] float trailingGap() const { return std::min(width(), m_gap * m_progress); }

  private:
    void setProgress(float progress) {
      m_progress = progress;
      const bool fullyRevealed = progress >= 1.0F;
      setVisible(progress > 0.0F);
      setHitTestVisible(fullyRevealed);
      setExcludeSubtreeFromTabOrder(!fullyRevealed);
      m_viewport->setClipChildren(!fullyRevealed);
      markLayoutDirty();
    }

    LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override {
      LayoutConstraints natural = constraints;
      natural.minWidth = 0.0F;
      natural.hasMaxWidth = false;
      const auto size = m_action->measure(renderer, natural);
      return {(size.width + m_gap) * m_progress, size.height};
    }

    void doArrange(Renderer& renderer, const LayoutRect& rect) override {
      setPosition(rect.x, rect.y);
      setSize(rect.width, rect.height);
      const auto size = m_action->measure(renderer, {});
      const float gap = trailingGap();
      const float visibleWidth = rect.width - gap;
      const bool rtl = Style::rtl();
      m_viewport->arrange(renderer, {rtl ? gap : 0.0F, 0.0F, visibleWidth, rect.height});
      m_action->arrange(renderer, {rtl ? visibleWidth - size.width : 0.0F, 0.0F, size.width, rect.height});
    }

    Node* m_viewport = nullptr;
    Node* m_action = nullptr;
    float m_gap;
    float m_progress = 0.0F;
    bool m_revealed = false;
    AnimationManager::Id m_animation = 0;
  };

  void configureDecoration(Node& node) {
    node.setParticipatesInLayout(false);
    node.setHitTestVisible(false);
    node.setZIndex(-1);
  }

  constexpr auto isAction = [](const auto& node) { return node->participatesInLayout() && node->visible(); };

  bool isEndCap(const Button* button) {
    return button
        && (button->variant() == ButtonVariant::PrimaryCapsule
            || button->variant() == ButtonVariant::SingleActionCapsule
            || button->variant() == ButtonVariant::DestructiveCapsule);
  }

  void visitButtons(Node& node, bool visibleOnly, const auto& visitor, bool skipReveals = false) {
    if (skipReveals && dynamic_cast<ActionReveal*>(&node))
      return;
    if (auto* button = dynamic_cast<Button*>(&node)) {
      visitor(*button);
      return;
    }
    for (const auto& child : node.children()) {
      if (child->participatesInLayout() && (!visibleOnly || child->visible()))
        visitButtons(*child, visibleOnly, visitor, skipReveals);
    }
  }

  float leadingRevealProgress(const Node& node) {
    if (const auto* reveal = dynamic_cast<const ActionReveal*>(&node))
      return reveal->progress();
    const auto first = std::ranges::find_if(node.children(), isAction);
    return first != node.children().end() ? leadingRevealProgress(**first) : 0.0F;
  }

  std::pair<float, float> actionEdges(const Node& action) {
    const auto* reveal = dynamic_cast<const ActionReveal*>(&action);
    const float gap = reveal ? reveal->trailingGap() : 0.0F;
    return {action.x() + (Style::rtl() ? gap : 0.0F), action.x() + action.width() - (Style::rtl() ? 0.0F : gap)};
  }
} // namespace

JoinedActionRow::JoinedActionRow() : JoinedActionRow(EndCap::Trailing) {}

JoinedActionRow::JoinedActionRow(EndCap endCap) {
  setPadding(
      0.0F, endCap == EndCap::Trailing ? 0.0F : Style::spaceMd, 0.0F, endCap == EndCap::Leading ? 0.0F : Style::spaceMd
  );
  setGap(Style::spaceMd);
  setJustify(FlexJustify::End);
  setWrap(true);
  auto surface = std::make_unique<Flex>();
  surface->setFill(colorSpecFromRole(ColorRole::SurfaceContainerHigh));
  configureDecoration(*surface);
  m_surface = static_cast<Flex*>(addChild(std::move(surface)));
}

Button* JoinedActionRow::addAction(std::unique_ptr<Button> button, Action action) {
  switch (action) {
  case Action::Secondary:
    button->useJoinedAction();
    break;
  case Action::Primary:
    button->usePrimaryEndCap();
    break;
  case Action::Destructive:
    button->setVariant(ButtonVariant::Destructive);
    button->useJoinedActionGeometry();
    break;
  case Action::DestructiveEndCap:
    button->setVariant(ButtonVariant::DestructiveCapsule);
    button->usePrimaryEndCapGeometry();
    break;
  }
  return static_cast<Button*>(
      appendAction(std::move(button), action == Action::Primary || action == Action::DestructiveEndCap)
  );
}

void JoinedActionRow::addSplitAction(std::unique_ptr<Button> button, std::unique_ptr<Button> menu) {
  appendAction(makeJoinedSplitAction(std::move(button), std::move(menu)), false);
}

void JoinedActionRow::setLeadingActionRevealed(Node& action, bool revealed) {
  if (auto* slot = action.parent() ? dynamic_cast<ActionReveal*>(action.parent()->parent()) : nullptr) {
    slot->setRevealed(revealed);
    return;
  }

  auto* parent = dynamic_cast<Flex*>(action.parent());
  if (!parent || (!dynamic_cast<JoinedActionRow*>(parent) && !dynamic_cast<JoinedActionRow*>(parent->parent())))
    return;
  const auto it =
      std::ranges::find_if(parent->children(), [&action](const auto& child) { return child.get() == &action; });
  const auto index = static_cast<std::size_t>(it - parent->children().begin());
  // Leading slots carry their following gap so it contracts with the action.
  auto slot = std::make_unique<ActionReveal>(parent->removeChild(&action), parent->gap(), revealed);
  parent->setChildGapExcluded(parent->insertChildAt(index, std::move(slot)), true);
}

Node* JoinedActionRow::appendAction(std::unique_ptr<Node> action, bool endCap) {
  const auto directActions = children() | std::views::reverse;
  const auto previous =
      std::ranges::find_if(directActions, [](const auto& node) { return node->participatesInLayout(); });
  Node* preceding = previous == directActions.end() ? nullptr : previous->get();
  auto* added = addChild(std::move(action));
  const auto* previousButton = dynamic_cast<const Button*>(preceding);
  if (preceding
      && (endCap || (isEndCap(previousButton) && previousButton->variant() != ButtonVariant::SingleActionCapsule)))
    joinFinalActions(*preceding, *added);
  updatePadding();
  return added;
}

void JoinedActionRow::joinFinalActions(Node& first, Node& last) {
  auto pair = std::make_unique<Flex>();
  pair->setGap(Style::spaceSm);
  pair->addChild(removeChild(&first));
  pair->addChild(removeChild(&last));
  addChild(std::move(pair));
}

void JoinedActionRow::updatePadding() {
  Button* first = nullptr;
  Button* last = nullptr;
  visitButtons(*this, true, [&](Button& button) {
    if (!first)
      first = &button;
    last = &button;
  });
  auto* single = first == last ? first : nullptr;
  visitButtons(*this, false, [single](Button& button) {
    if (&button == single && button.variant() == ButtonVariant::Embedded) {
      button.setVariant(ButtonVariant::SingleActionCapsule);
      button.usePrimaryEndCapGeometry();
    } else if (&button != single && button.variant() == ButtonVariant::SingleActionCapsule) {
      button.useJoinedAction();
    }
  });
  const bool leadingEndCap = isEndCap(first);
  const bool trailingEndCap = isEndCap(last);
  float leadingPadding = leadingEndCap ? 0.0F : Style::spaceMd;
  if (!leadingEndCap && trailingEndCap) {
    const float progress = leadingRevealProgress(*this);
    if (progress > 0.0F && progress < 1.0F) {
      Button* firstPersistent = nullptr;
      visitButtons(
          *this, true,
          [&](Button& button) {
            if (!firstPersistent)
              firstPersistent = &button;
          },
          true
      );
      if (isEndCap(firstPersistent))
        leadingPadding *= progress;
    }
  }
  const float vertical =
      leadingEndCap || trailingEndCap ? 0.0F : (Style::controlHeightSm - Style::joinedActionHeight) / 2.0F;
  setPadding(vertical, trailingEndCap ? 0.0F : Style::spaceMd, vertical, leadingPadding);
}

LayoutSize JoinedActionRow::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
  updatePadding();
  return Flex::doMeasure(renderer, constraints);
}

void JoinedActionRow::doArrange(Renderer& renderer, const LayoutRect& rect) {
  updatePadding();
  Flex::doArrange(renderer, rect);
  const auto count = static_cast<std::size_t>(std::ranges::count_if(children(), isAction));
  while (m_separators.size() + 1 < count) {
    auto line = std::make_unique<Separator>();
    line->setOrientation(SeparatorOrientation::VerticalRule);
    configureDecoration(*line);
    m_separators.push_back(static_cast<Separator*>(addChild(std::move(line))));
  }

  float left = width();
  float right = 0.0F;
  const Node* previous = nullptr;
  std::size_t separatorIndex = 0;
  for (const auto& child : children()) {
    if (!isAction(child))
      continue;
    const float childRight = child->x() + child->width();
    left = std::min(left, child->x());
    right = std::max(right, childRight);
    if (previous) {
      const float top = std::max(previous->y(), child->y());
      const float bottom = std::min(previous->y() + previous->height(), child->y() + child->height());
      if (top < bottom) {
        const auto [previousLeft, previousRight] = actionEdges(*previous);
        const auto [childLeft, childContentRight] = actionEdges(*child);
        const float gapStart = std::min(previousRight, childContentRight);
        const float gapEnd = std::max(previousLeft, childLeft);
        const float x = std::round((gapStart + gapEnd - Style::borderWidth) / 2.0F);
        constexpr float separatorHeight = Style::baseGlyphSize;
        auto* separator = m_separators[separatorIndex++];
        separator->setVisible(true);
        const auto* reveal = dynamic_cast<const ActionReveal*>(previous);
        separator->setOpacity(reveal ? reveal->progress() : 1.0F);
        separator->arrange(
            renderer, {x, std::round((top + bottom - separatorHeight) / 2.0F), Style::borderWidth, separatorHeight}
        );
      }
    }
    previous = child.get();
  }
  const float surfaceLeft = left - (Style::rtl() ? paddingRight() : paddingLeft());
  const float surfaceRight = right + (Style::rtl() ? paddingLeft() : paddingRight());
  const float surfaceWidth = std::max(0.0F, surfaceRight - surfaceLeft);
  // The shared surface continues underneath the primary end cap's rounded leading edge.
  m_surface->setVisible(count > 0);
  m_surface->setRadius(std::min({surfaceWidth, height(), Style::controlHeightSm}) / 2.0F);
  m_surface->arrange(renderer, {surfaceLeft, 0.0F, surfaceWidth, height()});
  for (; separatorIndex < m_separators.size(); ++separatorIndex)
    m_separators[separatorIndex]->setVisible(false);
}

std::unique_ptr<Flex> makeJoinedSplitAction(std::unique_ptr<Button> action, std::unique_ptr<Button> menu) {
  auto group = std::make_unique<Flex>();
  const float radius = Style::scaledRadiusMd();
  constexpr float segmentHeight = Style::joinedActionHeight - 2.0F * Style::borderWidth;
  group->setAlign(FlexAlign::Stretch);
  group->setPadding(Style::borderWidth);
  group->setRadius(radius);
  action->useJoinedAction();
  action->setControlHeight(segmentHeight);
  group->addChild(std::move(action));

  auto seam = std::make_unique<Separator>();
  seam->setOrientation(SeparatorOrientation::VerticalRule);
  seam->setColor(clearColorSpec());
  group->addChild(std::move(seam));

  menu->setGlyph("chevron-down");
  menu->useJoinedAction();
  menu->setControlHeight(segmentHeight);
  menu->setMinWidth(2.0F * Style::spaceMd);
  menu->setPadding(Style::spaceXs);
  menu->setContentAlign(ButtonContentAlign::Start);
  group->addChild(std::move(menu));
  return group;
}
