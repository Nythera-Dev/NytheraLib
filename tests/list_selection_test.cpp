#include "ui/controls/list_selection.h"

#include <cstdint>
#include <print>
#include <vector>

namespace {
  bool expect(bool condition, const char* message) {
    std::println("{}: {}", condition ? "ok" : "FAIL", message);
    return condition;
  }
} // namespace

int main() {
  ListSelection selection;
  bool ok = true;
  selection.select(1, 5, 0);
  ok &= expect(selection.indices() == ListSelection::Container{1}, "plain click selects one row");
  selection.select(3, 5, KeyMod::Ctrl);
  ok &= expect(selection.indices() == ListSelection::Container{1, 3}, "Ctrl click adds a row");
  selection.select(4, 5, KeyMod::Shift);
  ok &= expect(selection.indices() == ListSelection::Container{3, 4}, "Shift selects anchor range");
  selection.select(0, 5, KeyMod::Ctrl | KeyMod::Shift);
  ok &= expect(
      selection.indices() == ListSelection::Container{0, 1, 2, 3, 4},
      "Ctrl+Shift adds a range to the existing selection"
  );

  selection.clear();
  const std::vector<std::size_t> occurrences{7, 2, 9, 4};
  selection.select(0, occurrences, 0);
  selection.select(2, occurrences, KeyMod::Shift);
  ok &= expect(
      selection.indices() == ListSelection::Container{7, 2, 9},
      "range follows displayed order across non-selectable row gaps"
  );
  selection.clear();
  const std::vector<std::size_t> repeatedTrackOccurrences{3, 8};
  selection.select(0, repeatedTrackOccurrences, 0);
  selection.select(1, repeatedTrackOccurrences, KeyMod::Ctrl);
  ok &= expect(
      selection.indices() == ListSelection::Container{3, 8},
      "duplicate track entries remain distinct by occurrence"
  );
  return ok ? 0 : 1;
}
