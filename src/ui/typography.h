#pragma once

#include "ui/controls/label.h"
#include "ui/style.h"

// Semantic text roles shared by Nythera applications. Sizes are logical pixels
// and are multiplied by the caller's local content scale.
enum class TypographyRole {
  DialogueTitle,
  PageHeading,
  SectionHeading,
  Body,
  SupportingText,
};

struct TypographyStyle {
  float fontSize;
  FontWeight fontWeight;
};

[[nodiscard]] inline TypographyStyle typographyStyle(TypographyRole role, float scale = 1.0F) {
  switch (role) {
  case TypographyRole::DialogueTitle:
  case TypographyRole::PageHeading:
    return {Style::fontSizeHeader * scale, FontWeight::Bold};
  case TypographyRole::SectionHeading:
    return {Style::fontSizeTitle * scale, FontWeight::Bold};
  case TypographyRole::Body:
    return {Style::fontSizeBody * scale, FontWeight::Bold};
  case TypographyRole::SupportingText:
    return {Style::fontSizeCaption * scale, FontWeight::Normal};
  }
  return {Style::fontSizeBody * scale, FontWeight::Normal};
}

inline void applyTypography(Label& label, TypographyRole role, float scale = 1.0F) {
  const auto style = typographyStyle(role, scale);
  label.setFontSize(style.fontSize);
  label.setFontWeight(style.fontWeight);
}

// Preserve the original standalone picker heading for Shell.
[[nodiscard]] inline TypographyStyle pickerTitleStyle(float scale) {
  return typographyStyle(
      Style::embeddedControls() ? TypographyRole::DialogueTitle : TypographyRole::SectionHeading,
      scale
  );
}
