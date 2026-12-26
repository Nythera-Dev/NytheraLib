#include "render/text/pango_caret_map.h"
#include "tests/test_check.h"

#include <array>
#include <cstddef>
#include <pango/pangocairo.h>
#include <print>
#include <string>
#include <string_view>

namespace {

  struct LayoutOptions {
    int width = -1; // Pango units
    int maxLines = 0;
  };

  PangoLayout*
  makeLayout(PangoContext* context, std::string_view text, const LayoutOptions& options) {
    PangoLayout* layout = pango_layout_new(context);
    PangoFontDescription* font = pango_font_description_from_string("Sans 16px");
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_text(layout, text.data(), static_cast<int>(text.size()));
    pango_layout_set_width(layout, options.width);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    if (options.maxLines > 0) {
      pango_layout_set_height(layout, -options.maxLines);
      pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    }
    return layout;
  }

  bool hiddenByEllipsis(PangoLayout* layout, int index) {
    int lineIndex = 0;
    pango_layout_index_to_line_x(layout, index, FALSE, &lineIndex, nullptr);
    for (const GSList* node = pango_layout_get_line_readonly(layout, lineIndex)->runs;
         node != nullptr;
         node = node->next) {
      const PangoItem& item = *static_cast<const PangoLayoutRun*>(node->data)->item;
      if (index >= item.offset && index < item.offset + item.length) {
        return (item.analysis.flags & PANGO_ANALYSIS_FLAG_IS_ELLIPSIS) != 0;
      }
    }
    return false;
  }

  void
  checkMatchesPango(PangoContext* context, std::string_view text, const LayoutOptions& options) {
    PangoLayout* layout = makeLayout(context, text, options);
    const PangoCaretMap map(layout);
    const char* laidOut = pango_layout_get_text(layout);
    for (const char* p = laidOut;; p = g_utf8_next_char(p)) {
      const auto index = static_cast<std::size_t>(p - laidOut);
      if (hiddenByEllipsis(layout, static_cast<int>(index))) {
        continue;
      }

      PangoRectangle strong{};
      pango_layout_get_cursor_pos(layout, static_cast<int>(index), &strong, nullptr);
      const auto caret = map.caretAt(index);

      PangoRectangle character{};
      pango_layout_index_to_pos(layout, static_cast<int>(index), &character);
      const auto edges = map.charEdgesAt(index);

      const bool same = caret.x == strong.x
          && caret.y == strong.y
          && caret.height == strong.height
          && edges.leading == character.x
          && edges.trailing == character.x + character.width;
      if (!same) {
        std::println(
            stderr,
            "'{}' width {} index {}: caret {},{},{} expected {},{},{}; edges {}..{} expected "
            "{}..{}",
            text,
            options.width,
            index,
            caret.x,
            caret.y,
            caret.height,
            strong.x,
            strong.y,
            strong.height,
            edges.leading,
            edges.trailing,
            character.x,
            character.x + character.width
        );
      }
      TEST_CHECK(same);
      if (*p == '\0') {
        break;
      }
    }
    g_object_unref(layout);
  }

  void matchesPangoCase(PangoContext* context) {
    constexpr std::array<std::string_view, 15> kTexts{
        "",
        "The quick brown fox jumps over the lazy dog",
        "first\nsecond line that wraps somewhere\n\nafter a gap\n",
        "carriage\r\nreturn\ttab\ttab",
        "office affluent waffle fjord",
        "averyveryverylongwordwithoutanybreakopportunities",
        "e\u0301a\u0308 combining n\u0303 marks",
        "\u0627\u0644\u0633\u0644\u0627\u0645 \u0639\u0644\u064a\u0643\u0645",
        "abc \u0627\u0644\u0633\u0644\u0627\u0645 123 \u0639\u0644\u064a\u0643\u0645 def",
        "\u0627\u0644\u0633\u0644\u0627\u0645 abc 12 def \u0639\u0644\u064a\u0643\u0645",
        "\u05e9\u05dc\u05d5\u05dd \u05e2\u05d5\u05dc\u05dd, hello \u05e9\u05dc\u05d5\u05dd",
        "\u0939\u093f\u0928\u094d\u0926\u0940 \u0915\u094d\u0937\u0924\u094d\u0930\u093f\u092f "
        "\u0938\u094d\u0924\u094d\u0930\u0940",
        "\u6f22\u5b57\u304b\u306a\u4ea4\u3058\u308a\u6587 mixed \u30e9\u30c6\u30f3",
        "emoji \U0001f469\u200d\U0001f469\u200d\U0001f467 \U0001f1eb\U0001f1f7 "
        "\U0001f44d\U0001f3fd done",
        "\u05e9\u05dc\u05d5\u05dd \U0001f44d\U0001f3fd \u05e9\u20dd \u05e9\u05dc\u05d5\u05dd",
    };
    for (const PangoDirection direction : {PANGO_DIRECTION_LTR, PANGO_DIRECTION_RTL}) {
      pango_context_set_base_dir(context, direction);
      for (const std::string_view text : kTexts) {
        for (const int width : {-1, 40 * PANGO_SCALE, 130 * PANGO_SCALE}) {
          checkMatchesPango(context, text, {.width = width});
        }
        checkMatchesPango(context, text, {.width = 90 * PANGO_SCALE, .maxLines = 2});
      }
    }
    pango_context_set_base_dir(context, PANGO_DIRECTION_LTR);
    checkMatchesPango(context, "\u05d0\U0001f3fd", {.width = 24 * PANGO_SCALE});
    checkMatchesPango(context, std::string_view("ab\0cd", 5), {});
  }

  void longEllipsizedTextCase(PangoContext* context) {
    const std::string text(200000, 'x');
    const int width = 480 * PANGO_SCALE;
    PangoLayout* layout = makeLayout(context, text, {.width = width, .maxLines = 2});
    const PangoCaretMap map(layout);
    auto previous = map.caretAt(0);
    for (std::size_t i = 1; i <= text.size(); ++i) {
      const auto caret = map.caretAt(i);
      TEST_CHECK(caret.x >= 0 && caret.x <= width);
      TEST_CHECK(caret.y > previous.y || (caret.y == previous.y && caret.x >= previous.x));
      previous = caret;
    }
    g_object_unref(layout);
  }

  void clampsPastTheEndCase(PangoContext* context) {
    PangoLayout* layout = makeLayout(context, "short", {});
    const PangoCaretMap map(layout);
    TEST_CHECK(map.caretAt(500).x == map.caretAt(5).x);
    TEST_CHECK(map.charEdgesAt(500).leading == map.charEdgesAt(5).leading);
    g_object_unref(layout);
  }

  void clampsPastNulCase(PangoContext* context) {
    constexpr std::string_view kText("ab\0cd", 5);
    constexpr std::size_t kVisible = 2;
    PangoLayout* layout = makeLayout(context, kText, {});
    const PangoCaretMap map(layout);
    const auto end = map.caretAt(kVisible);
    TEST_CHECK(end.x > 0 && end.height > 0);
    for (std::size_t offset = kVisible + 1; offset <= kText.size(); ++offset) {
      const auto caret = map.caretAt(offset);
      TEST_CHECK(caret.x == end.x && caret.y == end.y && caret.height == end.height);
      const auto edges = map.charEdgesAt(offset);
      TEST_CHECK(edges.leading == end.x && edges.trailing == end.x);
    }
    g_object_unref(layout);
  }

} // namespace

int main() {
  PangoFontMap* fontMap = pango_cairo_font_map_new();
  PangoContext* context = pango_font_map_create_context(fontMap);
  matchesPangoCase(context);
  longEllipsizedTextCase(context);
  clampsPastTheEndCase(context);
  clampsPastNulCase(context);
  g_object_unref(context);
  g_object_unref(fontMap);
  return 0;
}
