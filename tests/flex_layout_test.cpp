#include "picker_test_renderer.h"
#include "test_check.h"
#include "ui/controls/flex.h"

#include <cmath>
#include <cstdlib>
#include <memory>

namespace {

  bool approx(float a, float b) { return std::fabs(a - b) < 0.5F; }

  std::unique_ptr<Flex>
  makeGrowingChild(float grow, float maxWidth = 0.0F, float maxHeight = 0.0F) {
    auto child = std::make_unique<Flex>();
    child->setFlexGrow(grow);
    if (maxWidth > 0.0F) {
      child->setMaxWidth(maxWidth);
    }
    if (maxHeight > 0.0F) {
      child->setMaxHeight(maxHeight);
    }
    return child;
  }

  void testVerticalClampedRedistribution() {
    nythera::test::PickerTestRenderer renderer;

    // Clamped child first, unbounded child second.
    {
      Flex column;
      column.setDirection(FlexDirection::Vertical);
      column.setAlign(FlexAlign::Stretch);
      column.setGap(8.0F);
      auto* clamped = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F, 0.0F, 230.0F)));
      auto* growing = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F)));

      LayoutConstraints constraints;
      constraints.minWidth = 600.0F;
      constraints.maxWidth = 600.0F;
      constraints.minHeight = 800.0F;
      constraints.maxHeight = 800.0F;
      (void)column.measure(renderer, constraints);
      column.arrange(renderer, {.width = 600.0F, .height = 800.0F});

      TEST_CHECK(approx(clamped->height(), 230.0F));
      TEST_CHECK(approx(growing->height(), 562.0F));
    }

    // Order independence: unbounded child first, clamped child second.
    {
      Flex column;
      column.setDirection(FlexDirection::Vertical);
      column.setAlign(FlexAlign::Stretch);
      column.setGap(8.0F);
      auto* growing = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F)));
      auto* clamped = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F, 0.0F, 230.0F)));

      LayoutConstraints constraints;
      constraints.minWidth = 600.0F;
      constraints.maxWidth = 600.0F;
      constraints.minHeight = 800.0F;
      constraints.maxHeight = 800.0F;
      (void)column.measure(renderer, constraints);
      column.arrange(renderer, {.width = 600.0F, .height = 800.0F});

      TEST_CHECK(approx(clamped->height(), 230.0F));
      TEST_CHECK(approx(growing->height(), 562.0F));
    }
  }

  void testMultiPassCascade() {
    nythera::test::PickerTestRenderer renderer;
    Flex column;
    column.setDirection(FlexDirection::Vertical);
    column.setAlign(FlexAlign::Stretch);
    auto* a = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F, 0.0F, 100.0F)));
    auto* b = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F, 0.0F, 200.0F)));
    auto* c = static_cast<Flex*>(column.addChild(makeGrowingChild(1.0F)));

    LayoutConstraints constraints;
    constraints.minWidth = 400.0F;
    constraints.maxWidth = 400.0F;
    constraints.minHeight = 600.0F;
    constraints.maxHeight = 600.0F;
    (void)column.measure(renderer, constraints);
    column.arrange(renderer, {.width = 400.0F, .height = 600.0F});

    TEST_CHECK(approx(a->height(), 100.0F));
    TEST_CHECK(approx(b->height(), 200.0F));
    TEST_CHECK(approx(c->height(), 300.0F));
  }

  void testHorizontalClampedRedistribution() {
    nythera::test::PickerTestRenderer renderer;
    Flex row;
    row.setDirection(FlexDirection::Horizontal);
    row.setAlign(FlexAlign::Stretch);
    auto* clamped = static_cast<Flex*>(row.addChild(makeGrowingChild(1.0F, 150.0F, 0.0F)));
    auto* growing = static_cast<Flex*>(row.addChild(makeGrowingChild(1.0F)));

    LayoutConstraints constraints;
    constraints.minWidth = 600.0F;
    constraints.maxWidth = 600.0F;
    constraints.minHeight = 100.0F;
    constraints.maxHeight = 100.0F;
    (void)row.measure(renderer, constraints);
    row.arrange(renderer, {.width = 600.0F, .height = 100.0F});

    TEST_CHECK(approx(clamped->width(), 150.0F));
    TEST_CHECK(approx(growing->width(), 450.0F));
  }

} // namespace

int main() {
  testVerticalClampedRedistribution();
  testMultiPassCascade();
  testHorizontalClampedRedistribution();
  return EXIT_SUCCESS;
}
