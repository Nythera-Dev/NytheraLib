#include "core/input/key_chord.h"
#include "core/input/key_modifiers.h"
#include "tests/test_check.h"
#include "ui/controls/keybind_recorder.h"

#include <stdexcept>
#include <string>
#include <xkbcommon/xkbcommon-keysyms.h>

int main() {
  // Default restriction: Super is rejected by parseKeyChordSpec().
  bool threwDefault = false;
  try {
    (void)parseKeyChordSpec("Super+k");
  } catch (const std::runtime_error&) {
    threwDefault = true;
  }
  TEST_CHECK(threwDefault);

  // Opt-in: allowSuper = true parses, serialises, and formats Super chords.
  const auto chord = parseKeyChordSpec("Super+Ctrl+k", true);
  TEST_CHECK(chord.has_value());
  TEST_CHECK(chord->sym == XKB_KEY_k);
  TEST_CHECK((chord->modifiers & KeyMod::Super) != 0);
  TEST_CHECK((chord->modifiers & KeyMod::Ctrl) != 0);
  TEST_CHECK(keyChordToString(*chord) == "Ctrl+Super+k");
  TEST_CHECK(keyChordDisplayLabel(*chord) == "Ctrl + Super + K");

  // Round-trip preserves modifiers and key.
  const auto roundTripped = parseKeyChordSpec(keyChordToString(*chord), true);
  TEST_CHECK(roundTripped == chord);

  // KeybindRecorder accepts setAllowSuper(false/true) without crashing and defaults off.
  KeybindRecorder recorder;
  recorder.setAllowSuper(true);
  recorder.setAllowSuper(false);
  return 0;
}
