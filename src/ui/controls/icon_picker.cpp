#include "ui/controls/icon_picker.h"

#include "i18n/i18n.h"
#include "system/icon_resolver.h"
#include "ui/builders.h"
#include "ui/controls/icon_presentation.h"
#include "ui/controls/picker_content.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/typography.h"
#include "util/string_utils.h"

#include <algorithm>
#include <map>
#include <memory>
#include <unordered_set>

class IconPickerTile final : public Flex {
public:
  explicit IconPickerTile(float scale) : m_scale(scale) {
    setDirection(FlexDirection::Vertical);
    setAlign(FlexAlign::Center);
    setJustify(FlexJustify::Center);
    setGap(Style::spaceXs * m_scale);
    setPadding(Style::spaceXs * m_scale);
    setRadius(Style::scaledRadiusMd(m_scale));
    clearBorder();
    auto icon = std::make_unique<IconPresentation>();
    icon->setGlyphSize(30.0F * m_scale);
    m_icon = icon.get();
    addChild(std::move(icon));
    addChild(
        ui::label({
            .out = &m_label,
            .text = "",
            .fontSize = Style::fontSizeCaption * m_scale,
            .maxWidth = 58.0F * m_scale,
            .maxLines = 1,
            .textAlign = TextAlign::Center,
        })
    );
  }
  IconPresentation* icon() const { return m_icon; }
  Label* label() const { return m_label; }

private:
  float m_scale = 1.0F;
  IconPresentation* m_icon = nullptr;
  Label* m_label = nullptr;
};

class IconPickerGridAdapter final : public picker::GridAdapter {
public:
  IconPickerGridAdapter(
      float scale,
      std::vector<std::string> names,
      std::vector<IconPickerCategory> categories,
      std::vector<IconPickerCategory> iconPacks
  )
      : m_scale(scale), m_entries(std::move(names)) {
    for (auto& category : categories)
      m_categories.emplace(
          category.name,
          std::unordered_set<std::string>(category.iconNames.begin(), category.iconNames.end())
      );
    for (auto& pack : iconPacks)
      m_packs.emplace(
          pack.name,
          std::unordered_set<std::string>(pack.iconNames.begin(), pack.iconNames.end())
      );
  }
  std::size_t catalogueSize() const override { return m_entries.size(); }
  std::string_view nameAt(std::size_t i) const override { return m_entries[i]; }
  bool inCategory(std::size_t i, std::string_view category) const override {
    const auto it = m_categories.find(category);
    return it != m_categories.end() && it->second.contains(m_entries[i]);
  }
  bool inSecondaryFilter(std::size_t i, std::string_view pack) const override {
    const auto it = m_packs.find(pack);
    return it != m_packs.end() && it->second.contains(m_entries[i]);
  }
  std::string itemTooltip(std::size_t index) const override { return visibleName(index); }
  std::string visibleName(std::size_t index) const {
    return index < itemCount() ? m_entries[m_visible[index]] : std::string{};
  }
  [[nodiscard]] std::unique_ptr<Node> createTile() override {
    return std::make_unique<IconPickerTile>(m_scale);
  }
  void bindTile(Node& tile, std::size_t index, bool selected, bool hovered) override {
    if (index >= m_visible.size()) {
      tile.setVisible(false);
      return;
    }
    auto* parts = static_cast<IconPickerTile*>(&tile);
    const auto& entry = m_entries[m_visible[index]];
    if (selected) {
      parts->setFill(colorSpecFromRole(ColorRole::Primary));
      parts->label()->setColor(colorSpecFromRole(ColorRole::OnPrimary));
    } else if (hovered) {
      parts->setFill(colorSpecFromRole(ColorRole::Hover));
      parts->label()->setColor(colorSpecFromRole(ColorRole::OnHover));
    } else {
      parts->clearFill();
      parts->label()->setColor(colorSpecFromRole(ColorRole::OnSurface));
    }
    parts->icon()->setThemedIconNames({entry});
    parts->label()->setText(entry);
    tile.setVisible(true);
  }

private:
  float m_scale;
  std::vector<std::string> m_entries;
  std::map<std::string, std::unordered_set<std::string>, std::less<>> m_categories;
  std::map<std::string, std::unordered_set<std::string>, std::less<>> m_packs;
};

IconPicker::IconPicker(float chromeScale, IconPickerOptions options)
    : m_chromeScale(std::max(0.1F, chromeScale)), m_selection(std::move(options.initialSelection)) {
  setDirection(FlexDirection::Vertical);
  setAlign(FlexAlign::Stretch);
  setGap(Style::spaceMd * m_chromeScale);
  setFlexGrow(1.0F);
  for (const auto& category : options.categories)
    m_categoryOptions.push_back(category.name);
  m_categoryOptions.push_back(i18n::tr("ui.dialogs.icon-picker.all-icons"));
  const auto initial = std::ranges::find(m_categoryOptions, options.initialCategory);
  std::vector<std::string> names;
  if (options.catalogue) {
    names = std::move(*options.catalogue);
  } else {
    auto icons = IconResolver::availableIcons();
    names.reserve(icons.size());
    std::map<std::string, std::vector<std::string>> groupedPacks;
    const bool buildPacks = options.iconPacks.empty();
    for (auto& entry : icons) {
      if (buildPacks && !entry.theme.empty())
        groupedPacks[entry.theme].push_back(entry.name);
      names.push_back(std::move(entry.name));
    }
    if (buildPacks) {
      const auto activeTheme = IconResolver::activeThemeName();
      if (const auto it = groupedPacks.find(activeTheme); it != groupedPacks.end()) {
        options.iconPacks.push_back({it->first, std::move(it->second)});
        groupedPacks.erase(it);
      }
      std::vector<std::string> remainingPacks;
      remainingPacks.reserve(groupedPacks.size());
      for (const auto& [packName, _] : groupedPacks)
        remainingPacks.push_back(packName);
      std::ranges::sort(remainingPacks, [](const std::string& a, const std::string& b) {
        const auto lowerA = StringUtils::toLower(a);
        const auto lowerB = StringUtils::toLower(b);
        return lowerA == lowerB ? a < b : lowerA < lowerB;
      });
      for (auto& packName : remainingPacks) {
        auto& packIcons = groupedPacks[packName];
        options.iconPacks.push_back({std::move(packName), std::move(packIcons)});
      }
    }
  }
  m_packOptions.push_back(i18n::tr("ui.dialogs.icon-picker.all-packs"));
  for (const auto& pack : options.iconPacks)
    m_packOptions.push_back(pack.name);
  const auto initialPack = options.initialIconPack.empty()
      ? m_packOptions.begin()
      : std::ranges::find(m_packOptions, options.initialIconPack);
  const std::size_t initialPackIndex = initialPack == m_packOptions.end()
      ? 0U
      : static_cast<std::size_t>(initialPack - m_packOptions.begin());
  m_adapter = std::make_unique<IconPickerGridAdapter>(
      m_chromeScale,
      std::move(names),
      std::move(options.categories),
      std::move(options.iconPacks)
  );
  picker::Content{m_searchInput, m_categorySelect, m_grid}.append(
      *this,
      *m_adapter,
      m_chromeScale,
      68.0F,
      i18n::tr("ui.dialogs.icon-picker.search-placeholder"),
      m_categoryOptions,
      initial == m_categoryOptions.end()
          ? 0U
          : static_cast<std::size_t>(initial - m_categoryOptions.begin()),
      [this](const std::string& value) { applyFilter(value); },
      [this](std::optional<std::size_t> index) {
        if (index && *index < m_adapter->itemCount()) {
          m_selection = IconPickerSelection{
              IconPickerSelection::Kind::ThemedName,
              m_adapter->visibleName(*index)
          };
          applySelectionToControls();
        }
      },
      picker::SecondarySelect{
          .out = &m_packSelect,
          .options = &m_packOptions,
          .initialIndex = initialPackIndex,
          .width = 170.0F
      },
      130.0F
  );
  auto actions = ui::row({.align = FlexAlign::Center, .gap = Style::spaceMd * m_chromeScale});
  const auto action =
      [&](std::string_view key, std::string_view glyph, std::function<void()> callback) {
        if (!callback)
          return;
        auto button = std::make_unique<Button>();
        button->setText(i18n::tr(key));
        button->useEmbeddedAction(glyph);
        button->setOnClick(std::move(callback));
        actions->addChild(std::move(button));
      };
  action("ui.dialogs.icon-picker.browse-image", "photo", std::move(options.onBrowse));
  action("ui.dialogs.icon-picker.restore-default", "restore", std::move(options.onRestoreDefault));
  actions->addChild(
      ui::label(
          {.out = &m_selectionLabel,
           .text = "",
           .color = colorSpecFromRole(ColorRole::OnSurface),
           .maxLines = 1,
           .ellipsize = TextEllipsize::Start,
           .flexGrow = 1.0F}
      )
  );
  applyTypography(*m_selectionLabel, TypographyRole::SupportingText, m_chromeScale);
  addChild(std::move(actions));
  applyFilter({});
  m_revealSelection = true;
}

void IconPicker::bindApplyButton(Button& button) {
  m_applyButton = &button;
  applySelectionToControls();
}

IconPicker::~IconPicker() {
  if (m_grid != nullptr)
    m_grid->setAdapter(nullptr);
}

InputArea* IconPicker::initialFocusArea() const noexcept {
  return picker::initialFocus(m_searchInput);
}

std::optional<IconPickerSelection> IconPicker::currentSelection() const { return m_selection; }

void IconPicker::setSelection(std::optional<IconPickerSelection> selection) {
  m_selection = std::move(selection);
  m_revealSelection = true;
  m_grid->setSelectedIndex(std::nullopt);
  applySelectionToControls();
  markLayoutDirty();
}

void IconPicker::doLayout(Renderer& renderer) {
  if (m_revealSelection
      && m_selection
      && m_selection->kind == IconPickerSelection::Kind::ThemedName)
    m_adapter->reveal(*m_grid, m_selection->value);
  m_revealSelection = false;
  Flex::doLayout(renderer);
}

LayoutSize IconPicker::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
  return measureByLayout(renderer, constraints);
}
void IconPicker::doArrange(Renderer& renderer, const LayoutRect& rect) {
  arrangeByLayout(renderer, rect);
}

void IconPicker::applyFilter(const std::string& filter) {
  if (!m_adapter || !m_grid)
    return;
  const auto index = m_categorySelect->selectedIndex();
  const auto category =
      index < m_categoryOptions.size() - 1 ? m_categoryOptions[index] : std::string{};
  std::string pack;
  if (m_packSelect != nullptr) {
    const auto packIndex = m_packSelect->selectedIndex();
    if (packIndex > 0 && packIndex < m_packOptions.size())
      pack = m_packOptions[packIndex];
  }
  const auto selected = m_selection && m_selection->kind == IconPickerSelection::Kind::ThemedName
      ? m_selection->value
      : std::string{};
  m_adapter->filter(*m_grid, filter, category, selected, pack);
  applySelectionToControls();
}

void IconPicker::applySelectionToControls() {
  if (m_applyButton)
    m_applyButton->setEnabled(m_selection.has_value());
  if (m_selectionLabel) {
    const std::string text = !m_selection ? std::string{}
        : m_selection->kind == IconPickerSelection::Kind::ImagePath
        ? m_selection->value
        : "Theme icon: " + m_selection->value;
    m_selectionLabel->setText(text);
  }
}

float IconPicker::preferredDialogWidth(float scale) { return 620.0F * std::max(0.1F, scale); }
float IconPicker::preferredDialogHeight(float scale) { return 620.0F * std::max(0.1F, scale); }
