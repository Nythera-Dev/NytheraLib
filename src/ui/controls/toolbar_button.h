#pragma once

#include "ui/controls/button.h"
#include "ui/style.h"

#include <functional>
#include <memory>
#include <string_view>
#include <utility>

namespace ui {
  inline constexpr float kToolbarHeight = Style::controlHeightSm;
  inline constexpr float kToolbarButtonPadding = 5.0F;

  inline std::unique_ptr<Button> makeGhostToolbarButton(
      std::string_view text,
      std::function<void()> action,
      Button** out = nullptr
  ) {
    auto button = std::make_unique<Button>();
    button->setText(text);
    button->setVariant(ButtonVariant::Ghost);
    button->useForegroundHover();
    button->setControlHeight(kToolbarHeight);
    button->setPadding(kToolbarButtonPadding);
    button->setOnClick(std::move(action));
    if (out != nullptr)
      *out = button.get();
    return button;
  }

  inline void sizeSquareToolbarButton(Button& button, float size) {
    button.setControlHeight(size);
    button.setMinWidth(size);
    button.setMaxWidth(size);
  }
} // namespace ui
