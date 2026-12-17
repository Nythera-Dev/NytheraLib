#pragma once

#include "ui/controls/flex.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class InputArea;
class Input;
class Label;
class Select;
class Button;
class VirtualGridView;

struct IconPickerCategory {
  std::string name;
  std::vector<std::string> iconNames;
};

struct IconPickerSelection {
  enum class Kind { ThemedName, ImagePath };
  Kind kind = Kind::ThemedName;
  std::string value;

  bool operator==(const IconPickerSelection&) const = default;
};

struct IconPickerOptions {
  std::vector<IconPickerCategory> categories;
  std::string initialCategory;
  std::vector<IconPickerCategory> iconPacks;
  std::string initialIconPack;
  std::optional<IconPickerSelection> initialSelection;
  std::function<void()> onBrowse;
  std::function<void()> onRestoreDefault;
  // Hosts can enumerate off the UI thread, including an empty theme.
  std::optional<std::vector<std::string>> catalogue;
};

// A reusable searchable active-theme icon browser. Applications supply named
// categories and image browsing behavior, then host the content in their own
// dialog system.
class IconPicker : public Flex {
public:
  IconPicker(float chromeScale, IconPickerOptions options = {});
  ~IconPicker() override;

  [[nodiscard]] InputArea* initialFocusArea() const noexcept;
  [[nodiscard]] std::optional<IconPickerSelection> currentSelection() const;
  void setSelection(std::optional<IconPickerSelection> selection);

  void bindApplyButton(Button& button);

  [[nodiscard]] static float preferredDialogWidth(float scale);
  [[nodiscard]] static float preferredDialogHeight(float scale);

protected:
  void doLayout(Renderer& renderer) override;
  LayoutSize doMeasure(Renderer& renderer, const LayoutConstraints& constraints) override;
  void doArrange(Renderer& renderer, const LayoutRect& rect) override;

private:
  void applyFilter(const std::string& filter);
  void applySelectionToControls();

  float m_chromeScale = 1.0F;
  bool m_revealSelection = false;
  Input* m_searchInput = nullptr;
  Select* m_categorySelect = nullptr;
  Select* m_packSelect = nullptr;
  VirtualGridView* m_grid = nullptr;
  Button* m_applyButton = nullptr;
  Label* m_selectionLabel = nullptr;
  std::unique_ptr<class IconPickerGridAdapter> m_adapter;
  std::vector<std::string> m_categoryOptions;
  std::vector<std::string> m_packOptions;
  std::optional<IconPickerSelection> m_selection;
};
