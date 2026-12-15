#include "config/appearance.h"

#include "core/input/key_modifiers.h"

#include <algorithm>
#include <xkbcommon/xkbcommon-keysyms.h>

std::vector<KeyChord> defaultKeybindSet(KeybindAction action) {
  switch (action) {
  case KeybindAction::Validate:
    return {
        {.sym = XKB_KEY_Return, .modifiers = 0},
        {.sym = XKB_KEY_KP_Enter, .modifiers = 0},
        {.sym = XKB_KEY_space, .modifiers = 0},
    };
  case KeybindAction::Cancel:
    return {{.sym = XKB_KEY_Escape, .modifiers = 0}};
  case KeybindAction::Left:
    return {{.sym = XKB_KEY_Left, .modifiers = 0}};
  case KeybindAction::Right:
    return {{.sym = XKB_KEY_Right, .modifiers = 0}};
  case KeybindAction::Up:
    return {{.sym = XKB_KEY_Up, .modifiers = 0}};
  case KeybindAction::Down:
    return {{.sym = XKB_KEY_Down, .modifiers = 0}};
  case KeybindAction::TabNext:
    return {{.sym = XKB_KEY_Tab, .modifiers = 0}};
  case KeybindAction::TabPrevious:
    return {{.sym = XKB_KEY_ISO_Left_Tab, .modifiers = KeyMod::Shift}};
  case KeybindAction::CategoryNext:
    return {{.sym = XKB_KEY_Tab, .modifiers = KeyMod::Ctrl}};
  case KeybindAction::CategoryPrevious:
    return {{.sym = XKB_KEY_ISO_Left_Tab, .modifiers = KeyMod::Ctrl | KeyMod::Shift}};
  case KeybindAction::Delete:
    return {{.sym = XKB_KEY_Delete, .modifiers = 0}};
  case KeybindAction::Copy:
    return {{.sym = XKB_KEY_c, .modifiers = KeyMod::Ctrl}};
  case KeybindAction::Save:
    return {{.sym = XKB_KEY_s, .modifiers = KeyMod::Ctrl}};
  case KeybindAction::SelectAll:
    return {{.sym = XKB_KEY_a, .modifiers = KeyMod::Ctrl}};
  }
  return {};
}

float panelCardOpacityForTransparencyMode(
    PanelTransparencyMode mode,
    float panelBackgroundOpacity
) noexcept {
  const float backgroundOpacity = std::clamp(panelBackgroundOpacity, 0.0F, 1.0F);
  switch (mode) {
  case PanelTransparencyMode::Solid:
    return 1.0F;
  case PanelTransparencyMode::Soft:
    return std::clamp(backgroundOpacity + 0.08F, 0.82F, 0.92F);
  case PanelTransparencyMode::Glass:
    return std::clamp(backgroundOpacity + 0.10F, 0.62F, 0.75F);
  }
  return 1.0F;
}

float detachedPanelBackgroundOpacityForTransparencyMode(PanelTransparencyMode mode) noexcept {
  switch (mode) {
  case PanelTransparencyMode::Solid:
    return 1.0F;
  case PanelTransparencyMode::Soft:
    return 0.80F;
  case PanelTransparencyMode::Glass:
    return 0.55F;
  }
  return 1.0F;
}

namespace {
  const std::vector<KeyChord>& keybindSet(const KeybindsConfig& keybinds, KeybindAction action) {
    switch (action) {
    case KeybindAction::Validate:
      return keybinds.validate;
    case KeybindAction::Cancel:
      return keybinds.cancel;
    case KeybindAction::Left:
      return keybinds.left;
    case KeybindAction::Right:
      return keybinds.right;
    case KeybindAction::Up:
      return keybinds.up;
    case KeybindAction::Down:
      return keybinds.down;
    case KeybindAction::TabNext:
      return keybinds.tabNext;
    case KeybindAction::TabPrevious:
      return keybinds.tabPrevious;
    case KeybindAction::Delete:
      return keybinds.deleteEntry;
    case KeybindAction::Copy:
      return keybinds.copy;
    case KeybindAction::Save:
      return keybinds.save;
    case KeybindAction::SelectAll:
      return keybinds.selectAll;
    case KeybindAction::CategoryNext:
      return keybinds.categoryNext;
    case KeybindAction::CategoryPrevious:
      return keybinds.categoryPrevious;
    }
    return keybinds.validate;
  }

} // namespace

bool matchesConfiguredKeybind(
    const KeybindsConfig& keybinds,
    KeybindAction action,
    std::uint32_t sym,
    std::uint32_t modifiers
) {
  const auto& configured = keybindSet(keybinds, action);
  const auto active = configured.empty() ? defaultKeybindSet(action) : configured;
  return std::ranges::any_of(active, [sym, modifiers](const KeyChord& chord) {
    return keyChordMatches(chord, sym, modifiers);
  });
}
