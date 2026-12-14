#include "core/input/key_modifiers.h"
#include "render/scene/input_area.h"
#include "ui/controls/input.h"

#include <print>
#include <string>
#include <string_view>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace {
  bool expect(bool condition, const char* message) {
    if (!condition) {
      std::println(stderr, "input_readline_shortcuts_test: {}", message);
    }
    return condition;
  }

  void sendKey(Input& input, std::uint32_t sym, std::uint32_t utf32, std::uint32_t modifiers) {
    input.inputArea()->dispatchKey(sym, utf32, modifiers, true);
  }

  void ctrlA(Input& input) { sendKey(input, 'a', 0, KeyMod::Ctrl); }
  void ctrlE(Input& input) { sendKey(input, 'e', 0, KeyMod::Ctrl); }
  void ctrlB(Input& input) { sendKey(input, 'b', 0, KeyMod::Ctrl); }
  void ctrlF(Input& input) { sendKey(input, 'f', 0, KeyMod::Ctrl); }
  void ctrlW(Input& input) { sendKey(input, 'w', 0, KeyMod::Ctrl); }
  void ctrlU(Input& input) { sendKey(input, 'u', 0, KeyMod::Ctrl); }
  void ctrlK(Input& input) { sendKey(input, 'k', 0, KeyMod::Ctrl); }
  void altB(Input& input) { sendKey(input, 'b', 0, KeyMod::Alt); }
  void altF(Input& input) { sendKey(input, 'f', 0, KeyMod::Alt); }
  void altD(Input& input) { sendKey(input, 'd', 0, KeyMod::Alt); }
  void type(Input& input, char c) { sendKey(input, c, c, 0); }

  void setup(Input& input, std::string_view value, bool readlineShortcuts) {
    Input::setReadlineShortcutsEnabled(readlineShortcuts);
    input.setValue(value);
  }
} // namespace

int main() {
  bool ok = true;

  {
    Input input;
    setup(input, "original", false);
    input.selectAll();
    TextInputEdit composition;
    composition.hasPreedit = true;
    composition.preeditText = "temporary";
    input.textInputApplyEdit(composition);
    ok = expect(input.value() == "temporary", "preedit overlays selected text") && ok;
    ok = expect(
             input.textInputState().surroundingText == "original",
             "IME sees committed surrounding text"
         )
        && ok;
    input.textInputResetPreedit();
    ok = expect(input.value() == "original", "cancelling preedit restores selected text") && ok;
    input.textInputApplyEdit(composition);
    TextInputEdit commit;
    commit.hasCommitText = true;
    commit.commitText = "replacement";
    input.textInputApplyEdit(commit);
    ok = expect(input.value() == "replacement", "commit replaces the preedit selection") && ok;
    sendKey(input, 'z', 0, KeyMod::Ctrl);
    ok =
        expect(input.value() == "original", "undo restores the text replaced by composition") && ok;
  }

  // An empty Wayland preedit must preserve a selected range. Updating and cancelling a real
  // preedit must keep the committed surrounding text and the original selection.
  {
    Input input;
    setup(input, "report.txt", false);
    input.selectRange(0, 6);
    TextInputEdit composition;
    composition.hasPreedit = true;
    input.textInputApplyEdit(composition);
    auto state = input.textInputState();
    ok = expect(
             input.value() == "report.txt" && state.anchor == 0 && state.cursor == 6,
             "empty preedit leaves the selected text intact"
         )
        && ok;

    input.selectRange(2, 4);
    composition.preeditText = "a";
    input.textInputApplyEdit(composition);
    ok = expect(input.value() == "reart.txt", "preedit replaces the selected text") && ok;
    ok = expect(
             input.textInputState().surroundingText == "report.txt",
             "IME surrounding text excludes the visible preedit"
         )
        && ok;
    composition.preeditText = "ab";
    input.textInputApplyEdit(composition);
    ok =
        expect(input.value() == "reabrt.txt", "preedit update replaces the previous preedit") && ok;
    input.textInputResetPreedit();
    state = input.textInputState();
    ok = expect(
             input.value() == "report.txt" && state.anchor == 2 && state.cursor == 4,
             "cancelling preedit restores the original selection"
         )
        && ok;
  }

  // An explicit selection made during composition cancels the temporary text. A following edit
  // still replaces that newly selected range.
  {
    Input input;
    setup(input, "report.txt", false);
    input.selectRange(0, 6);
    TextInputEdit composition;
    composition.hasPreedit = true;
    composition.preeditText = "x";
    input.textInputApplyEdit(composition);
    input.selectRange(2, 4);
    ok = expect(input.value() == "report.txt", "selection change cancels preedit") && ok;
    sendKey(input, 'X', 'X', KeyMod::Shift);
    ok =
        expect(input.value() == "reXrt.txt", "editing after cancellation uses new selection") && ok;
    input.textInputApplyEdit(composition);
    input.selectAll();
    sendKey(input, 'Y', 'Y', KeyMod::Shift);
    ok =
        expect(input.value() == "Y", "select all during composition replaces committed text") && ok;
  }

  // Focus loss must remove the visible composition before submitting the field value.
  {
    Input input;
    setup(input, "report.txt", false);
    std::string submitted;
    input.setSubmitOnFocusLoss(true);
    input.setOnSubmit([&](const std::string& value) { submitted = value; });
    input.inputArea()->dispatchFocusGain();
    input.selectRange(0, 6);
    TextInputEdit composition;
    composition.hasPreedit = true;
    composition.preeditText = "tmp";
    input.textInputApplyEdit(composition);
    input.inputArea()->dispatchFocusLoss();
    ok = expect(
             input.value() == "report.txt" && submitted == "report.txt",
             "focus loss submits the restored committed value"
         )
        && ok;
  }

  // XKB dead-key previews cancel without changing the value, and a composed character replaces
  // the selection as one undoable edit.
  {
    Input input;
    setup(input, "report.txt", false);
    input.selectRange(0, 6);
    input.inputArea()->dispatchKey(XKB_KEY_dead_acute, 0xB4, 0, true, true);
    ok = expect(input.value() != "report.txt", "dead-key preview is visible") && ok;
    input.inputArea()->dispatchKey(XKB_KEY_Escape, 0, 0, true, false);
    ok = expect(input.value() == "report.txt", "Escape cancels the dead-key preview") && ok;

    input.selectRange(0, 6);
    input.inputArea()->dispatchKey(XKB_KEY_dead_acute, 0xB4, 0, true, true);
    input.inputArea()->dispatchKey(XKB_KEY_eacute, 0xE9, 0, true, false);
    ok = expect(input.value() == "\xc3\xa9.txt", "dead-key input commits the composed text") && ok;
    sendKey(input, 'z', 0, KeyMod::Ctrl);
    ok = expect(input.value() == "report.txt", "undo restores text replaced by composition") && ok;
  }

  // Ctrl+A: move the caret to the start of the field.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlA(input);
    type(input, 'x');
    ok = expect(input.value() == "xfoo bar", "Ctrl+A puts the caret at the start") && ok;
  }

  // Ctrl+E: move the caret to the end of the field.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlE(input);
    type(input, 'x');
    ok = expect(input.value() == "foo barx", "Ctrl+E puts the caret at the end") && ok;
  }

  // Ctrl+B: move the caret back one character.
  {
    Input input;
    setup(input, "abc", true);
    ctrlB(input);
    type(input, 'x');
    ok = expect(input.value() == "abxc", "Ctrl+B moves the caret back one character") && ok;
  }

  // Ctrl+F: move the caret forward one character.
  {
    Input input;
    setup(input, "abc", true);
    ctrlA(input);
    ctrlF(input);
    type(input, 'x');
    ok = expect(input.value() == "axbc", "Ctrl+F moves the caret forward one character") && ok;
  }

  // Alt+B: move the caret back one word.
  {
    Input input;
    setup(input, "foo bar", true);
    altB(input);
    type(input, 'x');
    ok = expect(input.value() == "foo xbar", "Alt+B moves the caret back one word") && ok;
  }

  // Alt+F: move the caret forward one word.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlA(input);
    altF(input);
    type(input, 'x');
    ok = expect(input.value() == "foox bar", "Alt+F moves the caret forward one word") && ok;
  }

  // Ctrl+W: delete the word before the caret.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlW(input);
    ok = expect(input.value() == "foo ", "Ctrl+W deletes the previous word") && ok;
  }

  // Ctrl+U: clear the whole field.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlU(input);
    ok = expect(input.value().empty(), "Ctrl+U clears the whole field") && ok;
  }
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlA(input);
    ctrlF(input);
    ctrlF(input);
    ctrlF(input);
    ctrlU(input);
    ok = expect(input.value() == " bar", "Ctrl+U in the middle kills backward to start") && ok;
  }

  // Ctrl+K: delete from the caret to the end of the field.
  {
    Input input;
    setup(input, "foo bar", true);
    ctrlA(input);
    ctrlF(input);
    ctrlK(input);
    ok = expect(input.value() == "f", "Ctrl+K deletes the text after the caret") && ok;
  }

  // Alt+D: delete the word after the caret.
  {
    Input input;
    setup(input, "foo bar baz", true);
    ctrlA(input);
    altD(input);
    ok = expect(input.value() == " bar baz", "Alt+D deletes the next word") && ok;
  }

  // With readline shortcuts off, Ctrl+A selects all.
  {
    Input input;
    setup(input, "foo bar", false);
    ctrlA(input);
    type(input, 'x');
    ok = expect(input.value() == "x", "without readline shortcuts Ctrl+A stays \"select all\"")
        && ok;
  }

  // With readline shortcuts off, Ctrl+W does not delete words.
  {
    Input input;
    setup(input, "foo bar", false);
    ctrlW(input);
    ok = expect(input.value() == "foo bar", "without readline shortcuts Ctrl+W does nothing") && ok;
  }

  return ok ? 0 : 1;
}
