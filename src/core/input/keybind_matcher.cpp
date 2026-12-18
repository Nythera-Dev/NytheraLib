#include "core/input/keybind_matcher.h"

#include "core/input/key_chord.h"

namespace {

  std::array<std::optional<KeybindMatcher::Matcher>, 11> g_matchers{};

} // namespace

namespace KeybindMatcher {

  void setMatcher(KeybindAction action, Matcher matcher) {
    auto idx = static_cast<std::size_t>(action);
    if (idx < g_matchers.size()) {
      g_matchers[idx] = std::move(matcher);
    }
  }

  bool matches(KeybindAction action, std::uint32_t sym, std::uint32_t modifiers) {
    if (action != KeybindAction::Validate && isPrintableKey(sym) && modifiers == 0) {
      return false;
    }
    auto idx = static_cast<std::size_t>(action);
    if (idx < g_matchers.size() && g_matchers[idx] && *g_matchers[idx]) {
      return (*g_matchers[idx])(sym, modifiers);
    }
    // Standalone consumers inherit navigation without installing app-specific matchers.
    switch (action) {
    case KeybindAction::Validate:
    case KeybindAction::Left:
    case KeybindAction::Right:
    case KeybindAction::Up:
    case KeybindAction::Down:
    case KeybindAction::TabNext:
    case KeybindAction::TabPrevious:
      return matchesConfiguredKeybind({}, action, sym, modifiers);
    default:
      return false;
    }
  }

} // namespace KeybindMatcher
