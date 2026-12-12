#pragma once

#include "ui/controls/flex.h"

#include <vector>

class Button;
class Separator;

class JoinedActionRow final : public Flex {
public:
  enum class EndCap { None, Leading, Trailing };
  enum class Action { Secondary, Primary, Destructive, DestructiveEndCap };
  JoinedActionRow();
  explicit JoinedActionRow(EndCap endCap);
  Button* addAction(std::unique_ptr<Button> button, Action action = Action::Secondary);
  void addSplitAction(std::unique_ptr<Button> button, std::unique_ptr<Button> menu);
  // Opt in leading secondary actions after assembling the row and before presenting it.
  // Pass the whole split control to reveal it as one action. Keep a trailing action mounted.
  static void setLeadingActionRevealed(Node& action, bool revealed);
  // Keep the final pair together, with a gap and no separator between them.
  void joinFinalActions(Node& first, Node& last);

private:
  Node* appendAction(std::unique_ptr<Node> action, bool endCap);
  void updatePadding();
  LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
  void doArrange(Renderer& renderer, const LayoutRect& rect) override;

  Flex* m_surface = nullptr;
  std::vector<Separator*> m_separators;
};

[[nodiscard]] std::unique_ptr<Flex> makeJoinedSplitAction(std::unique_ptr<Button> action, std::unique_ptr<Button> menu);
