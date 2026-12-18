#pragma once

#include "render/animation/animation_manager.h"
#include "ui/controls/flex.h"
#include "ui/controls/roving_list_nav.h"
#include "ui/palette.h"

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

class Button;
class Box;
class InputArea;
class Separator;

class Segmented : public Flex {
public:
  Segmented();

  std::size_t addOption(std::string_view label);
  std::size_t addOption(std::string_view label, std::string_view glyph);

  void setSelectedIndex(std::size_t index);
  void setSelectedIndexSilently(std::size_t index);
  [[nodiscard]] std::size_t selectedIndex() const noexcept { return m_selected; }

  void setFontSize(float size);
  void setScale(float scale);

  void setOnChange(std::function<void(std::size_t)> callback);

  void setOptionEnabled(std::size_t index, bool enabled);
  void setOptionTooltip(std::size_t index, std::string_view text);
  void setCompact(bool compact);
  void clearOptions();

  void setPadding(float padding);
  void setPadding(float vertical, float horizontal);
  void setPadding(float top, float right, float bottom, float left);

  void setEnabled(bool enabled);
  void setSurfaceOpacity(float opacity);
  void setSurfaceRole(ColorRole role);
  [[nodiscard]] bool enabled() const noexcept { return m_enabled; }

  // When true, each segment gets flexGrow 1 so the group fills the available width (e.g. full bar).
  void setEqualSegmentWidths(bool equalWidths);
  // Restrained active tint and sliding underline for launcher navigation.
  void setQuietActiveStyle(bool enabled);
  // Opt into the continuous rounded track and 180 ms EaseOutCubic selection pill even when
  // process-wide Style::embeddedControls() is false (e.g. Shell Settings section selector).
  void setEmbeddedStyle(bool enabled);

  [[nodiscard]] InputArea* focusArea() const noexcept { return m_focusArea; }

  void setAnimationManager(AnimationManager* manager) override;
  void doLayout(Renderer& renderer) override;
  void doArrange(Renderer& renderer, const LayoutRect& rect) override {
    arrangeByLayout(renderer, rect);
  }

private:
  [[nodiscard]] std::unique_ptr<Separator> makeSegmentSeparator();
  [[nodiscard]] std::unique_ptr<Button>
  makeSegmentButton(std::string_view label, std::string_view glyph, std::size_t index);
  void applyButtonMetrics(Button& button) const;
  void refreshVariants();
  void applyOuterStyle();
  [[nodiscard]] float effectiveFontSize() const noexcept;

  RovingListNavController m_rovingNav;
  std::vector<Separator*> m_separators;
  std::vector<Button*> m_buttons;
  std::vector<bool> m_optionEnabled;
  void setSelectedIndexInternal(std::size_t index, bool notify);
  Box* m_activeUnderline = nullptr;
  Box* m_selectionPill = nullptr;
  AnimationManager::Id m_underlineAnimation = 0;
  AnimationManager::Id m_selectionAnimation = 0;
  std::optional<std::size_t> m_underlineSelection;
  float m_underlineTargetX = 0.0F;
  float m_pillTargetX = -1.0F;
  float m_pillTargetWidth = -1.0F;
  InputArea* m_focusArea = nullptr;
  std::size_t m_selected = 0;
  std::function<void(std::size_t)> m_onChange;
  float m_fontSize = 0.0F;
  float m_scale = 1.0F;
  bool m_equalSegmentWidths = false;
  bool m_compact = false;
  float m_outerPadding = 0.0F;
  float m_surfaceOpacity = 1.0F;
  ColorRole m_surfaceRole = ColorRole::SurfaceContainer;
  bool m_enabled = true;
  bool m_quietActiveStyle = false;
  bool m_embeddedStyle = false;
};
