#pragma once

#include "render/animation/animation_manager.h"
#include "render/scene/node.h"

// Slides one control or group horizontally as its layout width animates.
class ActionReveal final : public Node {
public:
  ActionReveal(std::unique_ptr<Node> action, bool revealed, float trailingGap = 0.0F);

  void setRevealed(bool revealed);
  void setAnimationManager(AnimationManager* manager) override;
  [[nodiscard]] float progress() const { return m_progress; }
  [[nodiscard]] float trailingGap() const;

private:
  void setProgress(float progress);
  LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
  void doArrange(Renderer& renderer, const LayoutRect& rect) override;

  Node* m_viewport = nullptr;
  Node* m_action = nullptr;
  float m_gap;
  float m_progress = 0.0F;
  bool m_revealed;
  AnimationManager::Id m_animation = 0;
};
