#include "ui/controls/glyph_picker.h"

#include "i18n/i18n.h"
#include "render/text/glyph_registry.h"
#include "ui/builders.h"
#include "ui/controls/picker_content.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/typography.h"
#include "util/string_utils.h"

#include <algorithm>
#include <memory>
#include <set>
#include <unordered_set>

class GlyphGridAdapter : public picker::GridAdapter {
public:
  struct Entry {
    std::string name;
    char32_t codepoint = 0;
    std::string category;
  };

  GlyphGridAdapter(float chromeScale) : m_chromeScale(chromeScale) {
    const auto& tabler = GlyphRegistry::tablerGlyphMetadata();
    const auto& aliases = GlyphRegistry::aliases();
    std::set<std::string> categories;

    std::unordered_set<std::string> seen;
    seen.reserve(tabler.size() + aliases.size());
    m_master.reserve(tabler.size() + aliases.size());

    for (const auto& [name, target] : aliases) {
      if (seen.insert(name).second) {
        if (const auto it = tabler.find(std::string(target)); it != tabler.end()) {
          m_master.push_back({name, it->second.codepoint, it->second.category});
          categories.insert(it->second.category);
        }
      }
    }
    for (const auto& [name, metadata] : tabler) {
      if (seen.insert(name).second) {
        m_master.push_back({name, metadata.codepoint, metadata.category});
        categories.insert(metadata.category);
      }
    }
    std::ranges::sort(m_master, {}, &Entry::name);
    m_categories.assign(categories.begin(), categories.end());

    m_visible.reserve(m_master.size());
  }
  std::size_t catalogueSize() const override { return m_master.size(); }
  std::string_view nameAt(std::size_t i) const override { return m_master[i].name; }
  bool inCategory(std::size_t i, std::string_view category) const override {
    return m_master[i].category == category;
  }

  [[nodiscard]] std::unique_ptr<Node> createTile() override {
    Glyph* glyphRaw = nullptr;
    auto tile = ui::column({
        .align = FlexAlign::Center,
        .justify = FlexJustify::Center,
        .padding = 0.0F,
        .configure = [this](Flex& flex) {
          flex.setRadius(Style::scaledRadiusMd(m_chromeScale));
          flex.clearBorder();
        },
    });
    tile->addChild(
        ui::glyph({
            .out = &glyphRaw,
            .glyphSize = 28.0F * m_chromeScale,
        })
    );
    tile->setUserData(glyphRaw);
    return tile;
  }

  void bindTile(Node& tile, std::size_t index, bool selected, bool hovered) override {
    if (index >= m_visible.size()) {
      tile.setVisible(false);
      return;
    }
    const Entry& entry = m_master[m_visible[index]];

    auto* flex = static_cast<Flex*>(&tile);
    auto* glyph = static_cast<Glyph*>(flex->userData());

    if (selected) {
      flex->setFill(colorSpecFromRole(ColorRole::Primary));
      if (glyph != nullptr) {
        glyph->setColor(colorSpecFromRole(ColorRole::OnPrimary));
      }
    } else if (hovered) {
      flex->setFill(colorSpecFromRole(ColorRole::Hover));
      if (glyph != nullptr) {
        glyph->setColor(colorSpecFromRole(ColorRole::OnHover));
      }
    } else {
      flex->clearFill();
      if (glyph != nullptr) {
        glyph->setColor(colorSpecFromRole(ColorRole::OnSurface));
      }
    }
    if (glyph != nullptr) {
      glyph->setGlyph(entry.name);
    }
  }

  [[nodiscard]] const std::vector<std::string>& categories() const noexcept { return m_categories; }

  [[nodiscard]] const Entry& entryAt(std::size_t visibleIndex) const {
    return m_master[m_visible[visibleIndex]];
  }

private:
  float m_chromeScale = 1.0F;
  std::vector<Entry> m_master;
  std::vector<std::string> m_categories;
};

GlyphPicker::GlyphPicker(float chromeScale) : m_chromeScale(std::max(0.1F, chromeScale)) {
  setDirection(FlexDirection::Vertical);
  setAlign(FlexAlign::Stretch);
  setGap(Style::spaceMd * m_chromeScale);
  setPadding(Style::spaceSm * m_chromeScale);

  const auto titleStyle = pickerTitleStyle(m_chromeScale);
  auto headerRow = ui::row({
      .align = FlexAlign::Center,
      .gap = Style::spaceSm * m_chromeScale,
  });
  headerRow->addChild(
      ui::label({
          .out = &m_title,
          .text = i18n::tr("ui.dialogs.glyph-picker.title"),
          .fontSize = titleStyle.fontSize,
          .fontWeight = titleStyle.fontWeight,
          .color = colorSpecFromRole(ColorRole::Primary),
      })
  );
  headerRow->addChild(ui::spacer());
  if (Style::closeButtonsEnabled()) {
    headerRow->addChild(
        ui::button({
            .glyph = "close",
            .glyphSize = Style::fontSizeBody * m_chromeScale,
            .variant = ButtonVariant::Default,
            .minWidth = Style::controlHeightSm * m_chromeScale,
            .minHeight = Style::controlHeightSm * m_chromeScale,
            .padding = Style::spaceXs * m_chromeScale,
            .radius = Style::scaledRadiusMd(m_chromeScale),
            .onClick = [this] {
              if (m_onCancel) {
                m_onCancel();
              }
            },
        })
    );
  }
  addChild(std::move(headerRow));

  m_adapter = std::make_unique<GlyphGridAdapter>(m_chromeScale);
  m_categoryOptions.reserve(m_adapter->categories().size() + 1);
  m_categoryOptions.push_back(i18n::tr("ui.dialogs.glyph-picker.all-categories"));
  for (const auto& category : m_adapter->categories()) {
    m_categoryOptions.push_back(category);
  }

  picker::Content{m_searchInput, m_categorySelect, m_grid}.append(
      *this,
      *m_adapter,
      m_chromeScale,
      56.0F,
      i18n::tr("ui.dialogs.glyph-picker.search-placeholder"),
      m_categoryOptions,
      0,
      [this](const std::string& value) { applyFilter(value); },
      [this](std::optional<std::size_t>) { applySelectionToButton(); }
  );
  applyFilter({});

  addChild(
      ui::row(
          {
              .align = FlexAlign::Center,
              .justify = FlexJustify::End,
              .gap = Style::spaceSm * m_chromeScale,
          },
          ui::button({
              .text = i18n::tr("common.actions.cancel"),
              .variant = ButtonVariant::Secondary,
              .minWidth = 92.0F * m_chromeScale,
              .minHeight = Style::controlHeight * m_chromeScale,
              .paddingV = Style::spaceSm * m_chromeScale,
              .paddingH = Style::spaceMd * m_chromeScale,
              .radius = Style::scaledRadiusMd(m_chromeScale),
              .onClick =
                  [this] {
                    if (m_onCancel) {
                      m_onCancel();
                    }
                  },
          }),
          ui::button({
              .out = &m_applyButton,
              .text = i18n::tr("common.actions.apply"),
              .variant = ButtonVariant::Primary,
              .minWidth = 92.0F * m_chromeScale,
              .minHeight = Style::controlHeight * m_chromeScale,
              .paddingV = Style::spaceSm * m_chromeScale,
              .paddingH = Style::spaceMd * m_chromeScale,
              .radius = Style::scaledRadiusMd(m_chromeScale),
              .onClick = [this] {
                if (!m_onApply) {
                  return;
                }
                const auto result = currentResult();
                if (result.has_value()) {
                  m_onApply(*result);
                }
              },
          })
      )
  );

  applySelectionToButton();
}

GlyphPicker::~GlyphPicker() {
  // Detach the adapter before m_grid (a child) gets destroyed by ~Node, since
  // VirtualGridView's pool tiles were minted by m_adapter and reference it.
  if (m_grid != nullptr) {
    m_grid->setAdapter(nullptr);
  }
}

void GlyphPicker::setTitle(std::string_view title) {
  if (m_title != nullptr) {
    m_title->setText(
        title.empty() ? i18n::tr("ui.dialogs.glyph-picker.title") : std::string(title)
    );
  }
}

void GlyphPicker::setInitialGlyph(std::optional<std::string> name) {
  m_pendingInitialGlyph = std::move(name);
  m_pendingInitialApplied = false;
  markLayoutDirty();
}

InputArea* GlyphPicker::initialFocusArea() const noexcept {
  return picker::initialFocus(m_searchInput);
}

void GlyphPicker::setEnabled(bool enabled) {
  if (m_enabled == enabled) {
    return;
  }
  m_enabled = enabled;
  if (m_searchInput != nullptr) {
    m_searchInput->setEnabled(enabled);
  }
  if (m_categorySelect != nullptr) {
    m_categorySelect->setEnabled(enabled);
  }
  if (m_applyButton != nullptr) {
    m_applyButton->setEnabled(enabled);
  }
  setOpacity(enabled ? 1.0F : 0.55F);
}

std::optional<GlyphPickerResult> GlyphPicker::currentResult() const {
  if (m_grid == nullptr || m_adapter == nullptr) {
    return std::nullopt;
  }
  const auto idx = m_grid->selectedIndex();
  if (!idx.has_value() || *idx >= m_adapter->itemCount()) {
    return std::nullopt;
  }
  const auto& entry = m_adapter->entryAt(*idx);
  return GlyphPickerResult{.name = entry.name, .codepoint = entry.codepoint};
}

void GlyphPicker::doLayout(Renderer& renderer) {
  if (!m_pendingInitialApplied
      && m_pendingInitialGlyph.has_value()
      && m_grid != nullptr
      && m_adapter != nullptr) {
    m_adapter->reveal(*m_grid, *m_pendingInitialGlyph);
    m_pendingInitialApplied = true;
  }

  Flex::doLayout(renderer);
}

LayoutSize GlyphPicker::doMeasure(Renderer& renderer, const LayoutConstraints& constraints) {
  return measureByLayout(renderer, constraints);
}

void GlyphPicker::doArrange(Renderer& renderer, const LayoutRect& rect) {
  arrangeByLayout(renderer, rect);
}

void GlyphPicker::applyFilter(const std::string& filter) {
  if (m_adapter == nullptr || m_grid == nullptr) {
    return;
  }
  const std::string category = m_categorySelect != nullptr && m_categorySelect->selectedIndex() > 0
      ? m_categoryOptions[m_categorySelect->selectedIndex()]
      : std::string{};
  const auto previousResult = currentResult();
  m_adapter
      ->filter(*m_grid, filter, category, previousResult ? previousResult->name : std::string{});
}

void GlyphPicker::applySelectionToButton() {
  if (m_applyButton == nullptr) {
    return;
  }
  const bool hasSelection = m_grid != nullptr && m_grid->selectedIndex().has_value();
  m_applyButton->setEnabled(hasSelection);
}

float GlyphPicker::preferredDialogWidth(float scale) { return 540.0F * std::max(0.1F, scale); }

float GlyphPicker::preferredDialogHeight(float scale) { return 540.0F * std::max(0.1F, scale); }
