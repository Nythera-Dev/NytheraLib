#pragma once

#include "render/core/renderer.h"
#include "render/scene/node.h"
#include "ui/controls/color_swatch_preview.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class Renderer;

enum class ContextSubmenuDirection : std::uint8_t {
  Right,
  Left,
};

struct ContextMenuControlEntry {
  std::int32_t id = 0;
  std::string label;
  bool enabled = true;
  bool separator = false;
  // Non-interactive group heading; entries below it read as members of the group.
  bool header = false;
  bool hasSubmenu = false;
  bool checkmark = false;
  bool radio = false;
  // Persistent checkmarks opt in through the existing toggle state so older
  // clients of the shared library retain the same entry layout.
  static constexpr std::int32_t PersistentUnchecked = 3;
  static constexpr std::int32_t PersistentChecked = 4;
  static constexpr std::int32_t TrailingCheckUnchecked = 5;
  static constexpr std::int32_t TrailingCheckChecked = 6;
  std::int32_t toggleState = -1;
  [[nodiscard]] bool keepsMenuOpen() const {
    return checkmark && toggleState >= PersistentUnchecked && toggleState <= PersistentChecked;
  }
  [[nodiscard]] bool hasTrailingCheck() const {
    return toggleState == TrailingCheckUnchecked || toggleState == TrailingCheckChecked;
  }
  [[nodiscard]] bool checked() const {
    return toggleState == 1
        || toggleState == PersistentChecked
        || toggleState == TrailingCheckChecked;
  }
  // Explicit hierarchy depth; each level adds one medium spacing step before row content.
  std::uint8_t indentLevel = 0;
  // Optional leading visual (dropdown-style rows): a small color dot, or a palette swatch strip.
  std::optional<ColorSpec> indicatorColor;
  ColorSwatchPreview swatchPreview;
  TextEllipsize ellipsize = TextEllipsize::End;
  // Appended for aggregate-initializer compatibility; chevrons remain separate from shortcuts.
  std::string shortcut;
  std::vector<ContextMenuControlEntry> submenuEntries;
  std::vector<std::string> iconNames;
  // Optional icon rendered in the shared leading toggle/indicator gutter.
  std::vector<std::string> actionIconNames;
  // Optional Nythera Tabler glyph, preferred over the system action icon names.
  std::string actionGlyph;
  // Untinted themed application/document icon rendered in the shared indicator gutter.
  std::vector<std::string> gutterIconNames;
  // Align child popup content to the parent edge after xdg-shell flips its placement.
  bool attachSubmenuContent = false;
  // Split rows reserve a separate hit target for the submenu.
  bool splitSubmenu = false;
  bool activateMainSection = false;
  std::string gutterFallbackGlyph;
};

class ContextMenuControl : public Node {
public:
  static constexpr std::size_t NoHighlight = static_cast<std::size_t>(-1);

  ContextMenuControl();

  void flipPersistentCheckmark(std::int32_t id);
  void setEntries(std::vector<ContextMenuControlEntry> entries);
  void setMaxVisible(std::size_t maxVisible);
  void setMenuWidth(float width);
  void setContentScale(float scale);
  void setReserveToggleSpace(bool reserve);
  void setSubmenuDirection(ContextSubmenuDirection direction);
  void setOpenSubmenuDirection(std::int32_t entryId, ContextSubmenuDirection direction);
  void clearOpenSubmenuDirection();
  void setOnActivate(std::function<void(const ContextMenuControlEntry&)> onActivate);
  void setOnSubmenuOpen(
      std::function<void(const ContextMenuControlEntry&, float rowCenterY)> onSubmenuOpen
  );
  void
  setOnRowHover(std::function<void(const ContextMenuControlEntry&, float rowCenterY)> callback);
  void setOnPointerHighlight(std::function<void(std::size_t index)> onPointerHighlight);
  void setRedrawCallback(std::function<void()> redrawCallback);
  void setPointerHoverEnabled(bool enabled) noexcept;
  void resetPointerHoverTracking() noexcept { m_lastPointerHoverRow = NoHighlight; }

  void setHighlightedIndex(std::size_t index);
  [[nodiscard]] bool highlightFirstInteractive();
  [[nodiscard]] bool highlightLastInteractive();
  [[nodiscard]] bool moveHighlight(int delta);
  [[nodiscard]] bool moveHighlightByPage(int direction, std::size_t step);
  [[nodiscard]] bool highlightNextMatchingPrefix(std::string_view prefix, bool cycleSameLetter);
  [[nodiscard]] bool activateHighlighted();
  [[nodiscard]] bool openHighlightedSubmenu();
  [[nodiscard]] std::size_t highlightedIndex() const noexcept { return m_highlightedIndex; }
  [[nodiscard]] const std::vector<ContextMenuControlEntry>& entries() const noexcept {
    return m_entries;
  }
  [[nodiscard]] std::size_t entryCount() const noexcept { return m_entries.size(); }
  [[nodiscard]] float rowTop(std::size_t index) const noexcept;
  [[nodiscard]] float rowBottom(std::size_t index) const noexcept;

  [[nodiscard]] float preferredHeight() const;
  [[nodiscard]] static float preferredHeight(
      const std::vector<ContextMenuControlEntry>& entries,
      std::size_t maxVisible,
      float scale = 1.0F
  );
  // Width that fits the widest entry without elision (label + toggle/submenu slots + padding).
  [[nodiscard]] static float preferredWidth(
      Renderer& renderer,
      const std::vector<ContextMenuControlEntry>& entries,
      float scale = 1.0F,
      bool reserveToggleSpace = false
  );

private:
  struct RowVisual {
    std::function<void(bool)> apply;
    float y = 0.0F;
    float height = 0.0F;
    bool interactive = false;
  };

  void doLayout(Renderer& renderer) override;
  void rebuild(Renderer& renderer);
  void rebuildRows(Renderer& renderer);
  void activateEntry(const ContextMenuControlEntry& entry, float rowCenterY);
  void handleRowPointerHover(std::size_t index);
  void applyHighlightVisuals();
  [[nodiscard]] ContextSubmenuDirection
  chevronDirectionFor(const ContextMenuControlEntry& entry) const noexcept;
  [[nodiscard]] std::size_t firstInteractiveIndex() const noexcept;

  std::vector<ContextMenuControlEntry> m_entries;
  std::vector<RowVisual> m_rows;
  std::size_t m_maxVisible = 14;
  std::size_t m_highlightedIndex = 0;
  std::size_t m_lastPointerHoverRow = NoHighlight;
  float m_menuWidth = 246.0F;
  float m_contentScale = 1.0F;
  ContextSubmenuDirection m_submenuDirection = ContextSubmenuDirection::Right;
  std::optional<std::int32_t> m_openSubmenuEntryId;
  ContextSubmenuDirection m_openSubmenuDirection = ContextSubmenuDirection::Right;
  bool m_needsRebuild = true;
  bool m_reserveToggleSpace = false;
  bool m_pointerHoverEnabled = true;
  std::function<void(const ContextMenuControlEntry&)> m_onActivate;
  std::function<void(const ContextMenuControlEntry&, float rowCenterY)> m_onSubmenuOpen;
  std::function<void(const ContextMenuControlEntry&, float rowCenterY)> m_onRowHover;
  std::function<void(std::size_t)> m_onPointerHighlight;
  std::function<void()> m_redrawCallback;
};
