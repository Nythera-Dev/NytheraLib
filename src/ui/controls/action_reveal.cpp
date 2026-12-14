#include "ui/controls/action_reveal.h"

#include "ui/style.h"

#include <algorithm>
#include <utility>

ActionReveal::ActionReveal(std::unique_ptr<Node> action, bool revealed, float trailingGap)
    : m_gap(trailingGap), m_revealed(revealed) {
  m_viewport = addChild(std::make_unique<Node>());
  m_action = m_viewport->addChild(std::move(action));
  setProgress(revealed ? 1.0F : 0.0F);
}

void ActionReveal::setRevealed(bool revealed) {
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
      m_progress,
      end,
      Style::animNormal,
      Easing::EaseInOutCubic,
      [this](float progress) { setProgress(progress); },
      {},
      this
  );
  markLayoutDirty();
}

void ActionReveal::setAnimationManager(AnimationManager* manager) {
  if (auto* previous = animationManager(); previous && previous != manager) {
    previous->cancel(m_animation);
    m_animation = 0;
    setProgress(m_revealed ? 1.0F : 0.0F);
  }
  Node::setAnimationManager(manager);
}

float ActionReveal::trailingGap() const { return std::min(width(), m_gap * m_progress); }

void ActionReveal::setProgress(float progress) {
  m_progress = progress;
  const bool fullyRevealed = progress >= 1.0F;
  setVisible(progress > 0.0F);
  setHitTestVisible(fullyRevealed);
  setExcludeSubtreeFromTabOrder(!fullyRevealed);
  m_viewport->setClipChildren(!fullyRevealed);
  markLayoutDirty();
}

LayoutSize ActionReveal::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
  LayoutConstraints natural = constraints;
  natural.minWidth = 0.0F;
  natural.hasMaxWidth = false;
  const auto size = m_action->measure(renderer, natural);
  return {(size.width + m_gap) * m_progress, size.height};
}

void ActionReveal::doArrange(Renderer& renderer, const LayoutRect& rect) {
  setPosition(rect.x, rect.y);
  setSize(rect.width, rect.height);
  const auto size = m_action->measure(renderer, {});
  const float gap = trailingGap();
  const float visibleWidth = rect.width - gap;
  const bool rtl = Style::rtl();
  m_viewport->arrange(renderer, {rtl ? gap : 0.0F, 0.0F, visibleWidth, rect.height});
  m_action->arrange(
      renderer,
      {rtl ? visibleWidth - size.width : 0.0F, 0.0F, size.width, rect.height}
  );
}
