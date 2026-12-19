#include "core/files/directory_scanner.h"
#include "core/files/file_display_format.h"
#include "i18n/i18n.h"
#include "render/core/renderer.h"
#include "render/core/texture_manager.h"
#include "render/scene/glyph_node.h"
#include "render/scene/input_dispatcher.h"
#include "render/scene/text_node.h"
#include "render/text/glyph_registry.h"
#include "ui/controls/box.h"
#include "ui/controls/context_menu.h"
#include "ui/controls/flex.h"
#include "ui/controls/glyph.h"
#include "ui/controls/icon_presentation.h"
#include "ui/controls/image.h"
#include "ui/controls/label.h"
#include "ui/dialogs/file_entry_appearance.h"
#include "ui/dialogs/file_entry_row.h"
#include "ui/dialogs/file_entry_tile.h"
#include "ui/dialogs/file_icon.h"
#include "ui/dialogs/file_view_metrics.h"
#include "ui/style.h"
#include "ui/views/table_row_viewport.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <linux/input-event-codes.h>

namespace {
  class StubTextures final : public TextureManager {
  public:
    TextureHandle loadFromFile(const std::string&, int, bool) override { return {}; }
    TextureHandle loadFromEncodedBytes(const std::uint8_t*, std::size_t, bool) override {
      return {};
    }
    TextureHandle loadFromRgba(const std::uint8_t*, int, int, bool) override { return {}; }
    TextureHandle
    loadFromRaw(const std::uint8_t*, std::size_t, int, int, int, PixmapFormat, bool) override {
      return {};
    }
    TextureHandle
    loadFromPixels(const std::uint8_t*, int, int, TextureDataFormat, TextureFilter, bool) override {
      return {};
    }
    TextureHandle createEmpty(int, int, TextureDataFormat, TextureFilter) override { return {}; }
    bool replace(
        TextureHandle&,
        const std::uint8_t*,
        int,
        int,
        TextureDataFormat,
        TextureFilter,
        bool
    ) override {
      return false;
    }
    bool updateSubImage(
        TextureHandle&,
        const std::uint8_t*,
        int,
        int,
        int,
        int,
        TextureDataFormat
    ) override {
      return false;
    }
    void unload(TextureHandle& handle) override { handle = {}; }
    void cleanup() override {}
    void abandonGpuResources() noexcept override {}
    void probeExtensions() override {}
  };

  class StubRenderer final : public Renderer {
  public:
    bool actionGlyphAvailable = true;

    TextMetrics measureText(
        std::string_view text,
        float size,
        const TextFont&,
        float maxWidth,
        int,
        TextAlign,
        TextEllipsize,
        bool
    ) override {
      const float natural = static_cast<float>(text.size()) * size * 0.5F;
      const float width = maxWidth > 0.0F ? std::min(natural, maxWidth) : natural;
      return {.width = width, .right = width, .bottom = size, .lineCount = 1};
    }
    TextMetrics measureFont(float size, const TextFont&) override { return {.bottom = size}; }
    TextMetrics measureGlyph(char32_t, float size) override {
      return actionGlyphAvailable ? TextMetrics{.width = size, .right = size, .bottom = size}
                                  : TextMetrics{};
    }
    void measureTextCursorStops(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        std::vector<float>&,
        const TextFont&
    ) override {}
    void measureTextCursorStopsWrapped(
        std::string_view,
        float,
        const std::vector<std::size_t>&,
        float,
        std::vector<TextCursorStop>&,
        const TextFont&
    ) override {}
    TextureManager& textureManager() override { return m_textures; }
    float renderScale() const noexcept override { return 1.0F; }

  private:
    StubTextures m_textures;
  };

  void near(float actual, float expected) { assert(std::abs(actual - expected) < 0.001F); }
} // namespace

int main(int argc, char** argv) {
  assert(argc == 2);
  assert(::setenv("NYTHERA_LIB_ASSETS_DIR", argv[1], 1) == 0);
  i18n::Service::instance().init("en");
  StubRenderer renderer;
  {
    FileEntryRow row(1.0F);
    FileEntryTile tile(1.0F, nullptr);
    const FileEntry entry{.name = "image.png", .absPath = "image.png"};
    row.setAllowThumbnailsAndMetadata(false);
    tile.setAllowThumbnailsAndMetadata(false);
    row.bind(renderer, entry, 0, 200.0F, false, false, false);
    tile.bind(renderer, entry, 0, 100.0F, 100.0F, false, false, false);
    const TextureHandle thumb{.id = TextureId{1}, .width = 10, .height = 10};
    row.showThumbnail(renderer, thumb);
    tile.showThumbnail(renderer, thumb);
    assert(!row.fileIcon()->visible() && !row.fileIcon()->allowFilesystemQueries());
    assert(!tile.fileIcon()->visible() && !tile.fileIcon()->allowFilesystemQueries());
    row.showThumbnail(renderer, {});
    tile.showThumbnail(renderer, {});
    assert(row.fileIcon()->visible() && tile.fileIcon()->visible());
  }
  {
    FileEntryRow row(1.0F);
    FileEntryTile tile(1.0F, nullptr);
    row.setAllowThumbnailsAndMetadata(false);
    tile.setAllowThumbnailsAndMetadata(false);
    const auto& rowName = dynamic_cast<const Label&>(
        *dynamic_cast<const ui::TableRowViewport*>(row.children()[1].get())
             ->strip()
             ->children()
             .front()
             ->children()[2]
    );
    const auto tileLabel = std::ranges::find_if(tile.children(), [](const auto& child) {
      return dynamic_cast<const Label*>(child.get()) != nullptr;
    });
    assert(tileLabel != tile.children().end());
    const auto& tileName = dynamic_cast<const Label&>(**tileLabel);
    FileEntry entry{.name = "<folder> & link", .absPath = "/links/folder", .isDir = true};
    for (bool symlink : {true, false}) {
      entry.isSymlink = symlink;
      row.bind(renderer, entry, 0, 200.0F, false, false, false);
      tile.bind(renderer, entry, 0, 100.0F, 100.0F, false, false, false);
      for (const auto* label : {&rowName, &tileName}) {
        const auto& text = dynamic_cast<const TextNode&>(*label->children().front());
        assert(text.useMarkup() == symlink);
        assert(label->text() == (symlink ? "<i>&lt;folder&gt; &amp; link</i>" : entry.name));
      }
    }
  }
  using filemanager::FileColumn;
  {
    const FileEntry entry{
        .name = "needle.txt",
        .absPath = "/scope/folder/needle.txt",
        .type = "text/plain"
    };
    const auto metrics = filemanager::fileViewMetrics(1.0F);
    FileEntryRow row(1.0F, metrics.listIcon);
    row.setAllowThumbnailsAndMetadata(false);
    const auto columns = filemanager::kDefaultSearchColumnLayout.displayed();
    row.setColumns(columns, {});
    row.bind(renderer, entry, 0, 800.0F, false, false, false);
    row.setSearchLocation("/scope/folder");
    row.layout(renderer);
    const auto& cells =
        dynamic_cast<const ui::TableRowViewport*>(row.children()[1].get())->strip()->children();
    const auto& name =
        dynamic_cast<const Label&>(*cells[cells.size() - columns.size()]->children()[2]);
    const auto& location =
        dynamic_cast<const Label&>(*cells[cells.size() - columns.size() + 1]->children()[0]);
    assert(name.text() == "needle.txt");
    assert(
        location.text() == "/scope/folder"
        && location.textAlign() == TextAlign::Start
        && location.ellipsize() == TextEllipsize::End
    );

    FileEntryTile tile(1.0F, nullptr, metrics.gridIcon);
    tile.setAllowThumbnailsAndMetadata(false);
    tile.bind(
        renderer,
        entry,
        0,
        metrics.gridCellWidth,
        metrics.gridCellHeight + 18.0F,
        false,
        false,
        false
    );
    tile.setSearchLocation("/scope/folder");
    tile.layout(renderer);
    const auto& subtitle = dynamic_cast<const Label&>(*tile.children().back());
    const auto filename = std::ranges::find_if(tile.children(), [](const auto& item) {
      const auto* label = dynamic_cast<const Label*>(item.get());
      return label && label->text() == "needle.txt";
    });
    assert(filename != tile.children().end());
    assert(
        subtitle.text() == "/scope/folder"
        && subtitle.ellipsize() == TextEllipsize::End
        && subtitle.y() >= (*filename)->y() + (*filename)->height()
    );
    assert(subtitle.y() + subtitle.height() <= tile.height());
  }
  assert(filemanager::clampFileViewScale(0.5F) == filemanager::kFileViewMinScale);
  assert(filemanager::clampFileViewScale(2.0F) == filemanager::kFileViewMaxScale);
  assert(filemanager::clampFileViewScale(1.000001F) == filemanager::kFileViewDefaultScale);
  for (const float zoom : {0.8F, 1.0F, 1.8F}) {
    const auto metrics = filemanager::fileViewMetrics(zoom);
    FileEntryRow row(1.0F, metrics.listIcon);
    auto& flex = *dynamic_cast<ui::TableRowViewport*>(row.children()[1].get())->strip();
    auto& nameCell = *flex.children()[0];
    auto& icon = *nameCell.children()[0];
    auto& image = *dynamic_cast<Image*>(nameCell.children()[1].get());
    auto& name = *dynamic_cast<Label*>(nameCell.children()[2].get());
    auto& size = *dynamic_cast<Label*>(flex.children()[1]->children()[0].get());
    auto& date = *dynamic_cast<Label*>(flex.children()[2]->children()[0].get());
    for (const float nameWidth : {160.0F, 260.0F, 480.0F}) {
      filemanager::FileColumns widths;
      widths[FileColumn::Name] = nameWidth;
      row.setColumns(filemanager::kDefaultFileColumns, widths);
      // Cover recycled rows, folder/file artwork, and filenames exceeding the
      // assigned column. No texture is rendered by this geometry-only test.
      for (const bool directory : {false, true}) {
        const FileEntry entry{
            .name = std::string(100, 'x') + (directory ? "" : ".png"),
            .absPath = directory ? "/nonexistent-nythera-layout-fixture/folder"
                                 : "/nonexistent-nythera-layout-fixture/image.png",
            .isDir = directory,
        };
        row.bind(renderer, entry, 0, 900.0F, true, true, false);
        assert(icon.visible() && !image.visible());
        const float nameX = name.x();
        const float sizeX = size.x();
        const float dateX = date.x();
        near(nameCell.x() + nameX, Style::spaceSm + metrics.listIcon + Style::spaceSm);
        near(name.width(), nameWidth - metrics.listIcon - Style::spaceSm);
        near(row.rowHeight(), metrics.listRowHeight);
        near(icon.width(), metrics.listIcon);
        if (directory)
          continue;
        // Model the visibility change made by refreshThumbnail when an async
        // thumbnail becomes ready, exercising the actual retained Flex tree.
        icon.setVisible(false);
        image.setVisible(true);
        row.layout(renderer);
        near(image.width(), metrics.listIcon);
        near(image.height(), metrics.listIcon);
        near(nameCell.x() + image.x(), Style::spaceSm);
        near(nameCell.y() + image.y(), (metrics.listRowHeight - metrics.listIcon) * 0.5F);
        near(name.x(), nameX);
        near(size.x(), sizeX);
        near(date.x(), dateX);
        assert(name.x() >= image.x() + image.width() + Style::spaceSm);
        assert(nameCell.x() + name.x() + name.width() <= flex.children()[1]->x() + size.x());
      }
    }
  }

  {
    FileEntryRow row(1.0F);
    auto& flex = *dynamic_cast<ui::TableRowViewport*>(row.children()[1].get())->strip();
    auto* nameCell = flex.children()[0].get();
    auto* sizeCell = flex.children()[1].get();
    auto* typeCell = flex.children()[3].get();
    auto* createdCell = flex.children()[4].get();
    auto* accessedCell = flex.children()[5].get();
    filemanager::FileColumns widths;
    widths[FileColumn::Name] = 220.0F;
    const std::array
        order{FileColumn::Type, FileColumn::Name, FileColumn::Accessed, FileColumn::Created};
    row.setColumns(order, widths);
    const FileEntry entry{
        .name = "fixture.txt",
        .absPath = "/nonexistent-nythera-layout-fixture/fixture.txt",
        .accessed = 1700000000,
        .hasAccessed = true,
        .type = "text/plain"
    };
    row.bind(renderer, entry, 0, 900.0F, true, false, false);
    assert(!sizeCell->visible());
    near(typeCell->x(), Style::spaceSm);
    near(nameCell->x(), typeCell->x() + widths[FileColumn::Type] + Style::spaceSm);
    near(nameCell->width(), widths[FileColumn::Name]);
    near(accessedCell->x(), nameCell->x() + nameCell->width() + Style::spaceSm);
    near(createdCell->x(), accessedCell->x() + widths[FileColumn::Accessed] + Style::spaceSm);
    assert(dynamic_cast<Label&>(*createdCell->children()[0]).text() == "—");
    assert(dynamic_cast<Label&>(*accessedCell->children()[0]).text() != "—");
    assert(!dynamic_cast<Label&>(*typeCell->children()[0]).text().empty());

    row.setColumns(filemanager::kDefaultFileColumns, widths);
    auto& size = dynamic_cast<Label&>(*sizeCell->children()[0]);
    auto folder = entry;
    folder.isDir = true;
    row.bind(renderer, folder, 0, 900.0F, false, false, false, 0);
    assert(size.text() == "0 items");
    row.bind(renderer, folder, 0, 900.0F, false, false, false, 1);
    assert(size.text() == "1 item");
    row.bind(renderer, folder, 0, 900.0F, false, false, false, 6);
    assert(size.text() == "6 items");
    row.bind(renderer, folder, 0, 900.0F, false, false, false);
    assert(size.text() == "—");
    row.bind(renderer, entry, 0, 900.0F, false, false, false);
    assert(size.text() == "0 B");
  }

  const auto actionIcon = [&](ContextMenuControl& menu, std::string glyphName) -> const Node& {
    menu.setMenuWidth(200.0F);
    menu.setEntries(
        {{.id = 1,
          .label = "Copy",
          .actionIconNames = {"edit-copy-symbolic", "edit-copy"},
          .actionGlyph = std::move(glyphName)}}
    );
    menu.layout(renderer);
    return *menu.children().front()->children().at(1);
  };

  assert(GlyphRegistry::contains("copy"));
  ContextMenuControl glyphMenu;
  const auto& glyph = actionIcon(glyphMenu, "copy");
  assert(dynamic_cast<const Glyph*>(&glyph) != nullptr);
  near(glyph.width(), 16.0F);
  near(glyph.height(), 16.0F);

  ContextMenuControl unknownNameMenu;
  const auto& unknownNameIcon = actionIcon(unknownNameMenu, "missing-action-icon-test");
  assert(dynamic_cast<const IconPresentation*>(&unknownNameIcon) != nullptr);
  assert(dynamic_cast<const FileIcon*>(&unknownNameIcon) == nullptr);
  near(unknownNameIcon.x(), glyph.x());
  near(unknownNameIcon.y(), glyph.y());
  near(unknownNameIcon.width(), glyph.width());
  near(unknownNameIcon.height(), glyph.height());

  renderer.actionGlyphAvailable = false;
  ContextMenuControl missingCodepointMenu;
  assert(
      dynamic_cast<const IconPresentation*>(&actionIcon(missingCodepointMenu, "copy")) != nullptr
  );

  ContextMenuControl menu;
  menu.setMenuWidth(200.0F);
  menu.setEntries(
      {{.id = 10, .label = "Disabled", .enabled = false},
       {.id = 20, .label = "Open"},
       {.separator = true},
       {.id = 30, .label = "Copy"}}
  );
  assert(menu.highlightedIndex() == 1);
  menu.setHighlightedIndex(ContextMenuControl::NoHighlight);
  menu.layout(renderer);
  assert(menu.highlightedIndex() == ContextMenuControl::NoHighlight);
  assert(!menu.activateHighlighted());
  assert(menu.moveHighlight(1) && menu.highlightedIndex() == 1);
  assert(menu.moveHighlight(1) && menu.highlightedIndex() == 3);
  menu.setHighlightedIndex(ContextMenuControl::NoHighlight);
  assert(menu.moveHighlight(-1) && menu.highlightedIndex() == 3);
  int activatedEntry = -1;
  menu.setOnActivate([&](const ContextMenuControlEntry& entry) { activatedEntry = entry.id; });
  menu.setHighlightedIndex(0);
  assert(menu.highlightedIndex() == 1);
  assert(menu.activateHighlighted() && activatedEntry == 20);
  menu.setHighlightedIndex(ContextMenuControl::NoHighlight);
  assert(!menu.activateHighlighted() && activatedEntry == 20);

  {
    InputDispatcher pointer;
    pointer.setSceneRoot(&menu);
    const auto rowCenter = [&](std::size_t index) {
      return (menu.rowTop(index) + menu.rowBottom(index)) * 0.5F;
    };
    const auto checkPointerHighlight = [&](std::size_t index) {
      assert(menu.highlightedIndex() == index);
      const auto& children = menu.children().at(index)->children();
      assert(dynamic_cast<const Box&>(*children.at(0)).style().fill == clearColor());
      assert(
          dynamic_cast<const Label&>(*children.at(1)).color() == colorForRole(ColorRole::Primary)
      );
    };
    pointer.pointerEnter(60, rowCenter(1), 1);
    pointer.pointerMotion(60, rowCenter(2), 1);
    checkPointerHighlight(1);
    pointer.pointerMotion(60, rowCenter(3), 1);
    pointer.pointerMotion(60, rowCenter(2), 1);
    checkPointerHighlight(3);
  }

  // An asynchronously configured submenu can flip direction while a
  // stationary pointer is pressing a different row in the same menu, and only
  // the open submenu row's chevron reverses until cleared.
  {
    ContextMenuControl viewMenu;
    viewMenu.setMenuWidth(240.0F);
    viewMenu.setEntries(
        {{.id = 100, .label = "Sort By", .submenuEntries = {{.label = "Name"}}},
         {.id = 50, .label = "Show Hidden Files", .checkmark = true, .toggleState = 0},
         {.id = 200,
          .label = "Columns",
          .submenuEntries = {
              {.id = 201,
               .label = "Document",
               .submenuEntries = {
                   {.id = 202,
                    .label = "Author",
                    .checkmark = true,
                    .toggleState = ContextMenuControlEntry::PersistentUnchecked},
               }}
          }}}
    );
    viewMenu.layout(renderer);
    int activated = 0;
    viewMenu.setOnActivate([&](const auto& entry) { activated = entry.id; });
    auto chevronCodepoint = [&](std::size_t rowIndex) {
      const auto& chevron = *viewMenu.children().at(rowIndex)->children().back();
      const auto* arrow = dynamic_cast<const GlyphNode*>(chevron.children().front().get());
      assert(arrow != nullptr);
      return arrow->codepoint();
    };
    const auto rightChevron = GlyphRegistry::lookup("chevron-right");
    const auto leftChevron = GlyphRegistry::lookup("chevron-left");
    assert(chevronCodepoint(0) == rightChevron);
    assert(chevronCodepoint(2) == rightChevron);

    InputDispatcher pointer;
    pointer.setSceneRoot(&viewMenu);
    const float rowY = (viewMenu.rowTop(1) + viewMenu.rowBottom(1)) * 0.5F;
    assert(pointer.pointerButton(60, rowY, BTN_LEFT, true, 1, 1, false));
    viewMenu.setOpenSubmenuDirection(100, ContextSubmenuDirection::Left);
    viewMenu.layout(renderer);
    assert(chevronCodepoint(0) == leftChevron);
    assert(chevronCodepoint(2) == rightChevron);
    (void)pointer.pointerButton(60, rowY, BTN_LEFT, false, 2, 2, false);
    assert(activated == 50);

    viewMenu.clearOpenSubmenuDirection();
    viewMenu.layout(renderer);
    assert(chevronCodepoint(0) == rightChevron);
    assert(chevronCodepoint(2) == rightChevron);

    viewMenu.flipPersistentCheckmark(202);
    assert(viewMenu.entries().at(2).submenuEntries.at(0).submenuEntries.at(0).checked());
  }

  renderer.actionGlyphAvailable = true;
  ContextMenuControl splitMenu;
  splitMenu.setMenuWidth(200.0F);
  int activations = 0;
  int submenus = 0;
  splitMenu.setOnActivate([&](const auto&) { ++activations; });
  splitMenu.setOnSubmenuOpen([&](const auto&, float) { ++submenus; });
  ContextMenuControlEntry split{
      .label = "Open Terminal Here",
      .submenuEntries = {{.label = "Terminal"}},
      .gutterIconNames = {"nythera-test-nonexistent-app-icon"},
      .splitSubmenu = true,
      .activateMainSection = true,
      .gutterFallbackGlyph = "terminal-2",
  };
  splitMenu.setEntries({split});
  splitMenu.layout(renderer);

  const auto* fallbackIcon =
      dynamic_cast<const IconPresentation*>(splitMenu.children().front()->children().at(1).get());
  assert(fallbackIcon != nullptr);
  const auto* fallbackGlyph = dynamic_cast<const Glyph*>(fallbackIcon->children().front().get());
  assert(fallbackGlyph && fallbackGlyph->visible());
  const auto* glyphNode = dynamic_cast<const GlyphNode*>(fallbackGlyph->children().front().get());
  assert(glyphNode && glyphNode->codepoint() == GlyphRegistry::lookup("terminal-2"));

  InputDispatcher input;
  input.setSceneRoot(&splitMenu);
  const float y = (splitMenu.rowTop(0) + splitMenu.rowBottom(0)) * 0.5F;
  const auto& splitRow = splitMenu.children().front()->children();
  const auto& background = dynamic_cast<const Box&>(*splitRow.at(0));
  const auto& label = dynamic_cast<const Label&>(*splitRow.at(2));
  assert(background.style().fill == colorForRole(ColorRole::Hover));
  assert(label.color() == colorForRole(ColorRole::OnHover));
  input.pointerEnter(60, y, 1);
  assert(background.style().fill == clearColor());
  assert(label.color() == colorForRole(ColorRole::Primary));
  assert(glyphNode->color() == colorForRole(ColorRole::Primary));
  input.pointerMotion(182, y, 1);
  assert(background.style().fill == clearColor());
  assert(label.color() == colorForRole(ColorRole::Primary));
  splitMenu.setPointerHoverEnabled(false);
  assert(background.style().fill == colorForRole(ColorRole::Hover));
  assert(label.color() == colorForRole(ColorRole::OnHover));
  splitMenu.setPointerHoverEnabled(true);

  const auto click = [&](float pressX, float releaseX) {
    (void)input.pointerButton(pressX, y, BTN_LEFT, true, 1, 1, false);
    (void)input.pointerButton(releaseX, y, BTN_LEFT, false, 2, 2, false);
  };
  click(60, 60);
  assert(activations == 1 && submenus == 0);
  click(182, 182);
  assert(activations == 1 && submenus == 1);
  click(60, 182);
  click(182, 60);
  assert(activations == 1 && submenus == 1);
  assert(splitMenu.activateHighlighted());
  assert(splitMenu.openHighlightedSubmenu());
  assert(activations == 2 && submenus == 2);
  split.activateMainSection = false;
  splitMenu.setEntries({split});
  splitMenu.layout(renderer);
  click(60, 60);
  assert(activations == 2 && submenus == 3);
  split.enabled = false;
  splitMenu.setEntries({split});
  splitMenu.layout(renderer);
  click(60, 60);
  click(182, 182);
  assert(!splitMenu.activateHighlighted() && !splitMenu.openHighlightedSubmenu());
  assert(activations == 2 && submenus == 3);

  // Stage 5 tests: Cut visual indication (50% icon, thumbnail, and text opacity;
  // 100% selection/hover background opacity; clean recycling on clear/rebind).
  {
    near(filemanager::fileEntryIconNameAlpha(false, false, false, false, true), 0.5F);
    near(filemanager::fileEntryIconNameAlpha(true, false, false, false, true), 0.5F);
    near(filemanager::fileEntryIconNameAlpha(true, true, true, false, true), 0.5F);
    near(filemanager::fileEntryIconNameAlpha(false, false, false, false, false), 1.0F);

    FileEntryRow row(1.0F);
    auto& flex = *dynamic_cast<ui::TableRowViewport*>(row.children()[1].get())->strip();
    auto& nameCell = *flex.children()[0];
    auto& image = *dynamic_cast<Image*>(nameCell.children()[1].get());
    const FileEntry entry{
        .name = "cut-target.txt",
        .absPath = "/nonexistent-nythera-layout-fixture/cut-target.txt",
        .isDir = false,
    };
    row.bind(renderer, entry, 0, 900.0F, true, false, false, std::nullopt, true);
    assert(row.isCut());
    near(image.opacity(), 0.5F);

    row.setVisualState(true, false, false, false);
    assert(!row.isCut());
    near(image.opacity(), 1.0F);

    row.setVisualState(false, false, false, true);
    assert(row.isCut());
    near(image.opacity(), 0.5F);
    row.clear();
    assert(!row.isCut());
    near(image.opacity(), 1.0F);

    FileEntryTile tile(1.0F, nullptr, 48.0F);
    tile.bind(renderer, entry, 0, 120.0F, 120.0F, true, false, false, true);
    assert(tile.isCut());
    tile.setVisualState(true, false, false, false);
    assert(!tile.isCut());
    tile.setVisualState(false, true, false, true);
    assert(tile.isCut());
    tile.clear(renderer);
    assert(!tile.isCut());
  }

  // Default 3-column mode (without setColumns, as used in FileDialogView):
  // the Name cell must grow to fill available space while keeping Size and Date
  // columns identically aligned across short, medium, and long filenames.
  {
    FileEntryRow row(1.0F);
    auto& flex = *dynamic_cast<ui::TableRowViewport*>(row.children()[1].get())->strip();
    auto* nameCell = flex.children()[0].get();
    auto* sizeCell = flex.children()[1].get();
    auto* dateCell = flex.children()[2].get();
    constexpr float kRowWidth = 760.0F;
    float expectedSizeX = -1.0F;
    float expectedDateX = -1.0F;
    const std::array names{
        std::string("a"),
        std::string("medium_name.txt"),
        std::string(120, 'w') + ".tar.gz"
    };
    for (const bool isDir : {false, true}) {
      for (const auto& name : names) {
        const FileEntry entry{
            .name = name,
            .absPath = "/nonexistent-nythera-layout-fixture/" + name,
            .isDir = isDir,
            .size = 2048,
        };
        row.bind(renderer, entry, 0, kRowWidth, false, false, false);
        if (expectedSizeX < 0.0F) {
          expectedSizeX = sizeCell->x();
          expectedDateX = dateCell->x();
        } else {
          near(sizeCell->x(), expectedSizeX);
          near(dateCell->x(), expectedDateX);
        }
        near(sizeCell->width(), 96.0F);
        near(dateCell->width(), 152.0F);
        assert(nameCell->x() + nameCell->width() <= sizeCell->x());
      }
    }
  }

  // Stage 3B: FileDisplayFormat & FileEntryRow display format tests
  {
    using nythera::files::DateTimeFormat;
    using nythera::files::FileDisplayFormat;
    using nythera::files::SizeUnitFormat;

    assert(nythera::files::formatByteSize(0, SizeUnitFormat::Binary) == "0 B");
    assert(nythera::files::formatByteSize(999, SizeUnitFormat::Decimal) == "999 B");
    assert(nythera::files::formatByteSize(1000, SizeUnitFormat::Binary) == "1000 B");
    assert(nythera::files::formatByteSize(1000, SizeUnitFormat::Decimal) == "1.0 kB");
    assert(nythera::files::formatByteSize(1024, SizeUnitFormat::Binary) == "1.0 KiB");
    assert(nythera::files::formatByteSize(1024, SizeUnitFormat::Decimal) == "1.0 kB");
    assert(nythera::files::formatByteSize(1024 * 1024, SizeUnitFormat::Binary, true) == "1.0 MiB");
    assert(nythera::files::formatByteSize(1'000'000, SizeUnitFormat::Decimal, true) == "1.0 MB");

    const auto scaledBin = nythera::files::scaleByteSize(1536, SizeUnitFormat::Binary);
    assert(
        scaledBin.unit == "KiB"
        && scaledBin.unitIndex == 1
        && std::abs(scaledBin.value - 1.5) < 0.001
    );
    const auto scaledDec = nythera::files::scaleByteSize(1500, SizeUnitFormat::Decimal);
    assert(
        scaledDec.unit == "kB"
        && scaledDec.unitIndex == 1
        && std::abs(scaledDec.value - 1.5) < 0.001
    );
    assert(nythera::files::formatCompactByteSize(1536, SizeUnitFormat::Binary) == "1.5 KiB");
    assert(nythera::files::formatCompactByteSize(1024, SizeUnitFormat::Binary) == "1 KiB");
    assert(nythera::files::formatCompactByteSize(1500, SizeUnitFormat::Decimal) == "1.5 kB");
    assert(nythera::files::formatCompactByteSize(1000, SizeUnitFormat::Decimal) == "1 kB");
    assert(nythera::files::formatFixedByteSize(512, SizeUnitFormat::Binary) == "512 B");
    assert(nythera::files::formatFixedByteSize(1024, SizeUnitFormat::Binary) == "1.0 KiB");
    assert(nythera::files::formatFixedByteSize(1'000'000, SizeUnitFormat::Decimal) == "1.0 MB");
    assert(nythera::files::formatAdaptiveByteSize(512, SizeUnitFormat::Binary) == "512 B");
    assert(nythera::files::formatAdaptiveByteSize(1536, SizeUnitFormat::Binary) == "1.5 KiB");
    assert(nythera::files::formatAdaptiveByteSize(12 * 1024, SizeUnitFormat::Binary) == "12 KiB");
    assert(nythera::files::formatAdaptiveByteSize(12'000, SizeUnitFormat::Decimal) == "12 kB");

    assert(nythera::files::dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat::Adaptive));
    assert(nythera::files::dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat::Relative));
    assert(!nythera::files::dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat::Iso));
    assert(!nythera::files::dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat::Locale));
    assert(!nythera::files::dateTimeFormatNeedsPeriodicRefresh(DateTimeFormat::Custom));

    assert(nythera::files::isValidCustomDateFormat("%Y-%m-%d"));
    assert(!nythera::files::isValidCustomDateFormat("   "));
    assert(!nythera::files::isValidCustomDateFormat("bad\nfmt"));

    // Anchor at a fixed local noon: 2026-06-15 12:00:00 local time.
    std::tm baseTm{};
    baseTm.tm_year = 2026 - 1900;
    baseTm.tm_mon = 5;
    baseTm.tm_mday = 15;
    baseTm.tm_hour = 12;
    baseTm.tm_min = 0;
    baseTm.tm_sec = 0;
    baseTm.tm_isdst = -1;
    const auto nowSec = static_cast<std::int64_t>(std::mktime(&baseTm));
    assert(nowSec > 0);

    const FileDisplayFormat adaptive{.dateFormat = DateTimeFormat::Adaptive};
    assert(nythera::files::formatUnixTimestamp(nowSec - 15, adaptive, nowSec) == "Just now");
    assert(nythera::files::formatUnixTimestamp(nowSec - 90, adaptive, nowSec) == "1 minute ago");
    assert(
        nythera::files::formatUnixTimestamp(nowSec - 42 * 60, adaptive, nowSec) == "42 minutes ago"
    );
    assert(
        nythera::files::formatUnixTimestamp(nowSec - 3 * 3600, adaptive, nowSec) == "Today at 09:00"
    );
    assert(
        nythera::files::formatUnixTimestamp(nowSec - 24 * 3600, adaptive, nowSec)
        == "Yesterday at 12:00"
    );
    assert(
        nythera::files::formatUnixTimestamp(nowSec - 10 * 86400, adaptive, nowSec)
        == "2026-06-05 12:00"
    );

    const FileDisplayFormat relative{.dateFormat = DateTimeFormat::Relative};
    assert(nythera::files::formatUnixTimestamp(nowSec - 20, relative, nowSec) == "Just now");
    assert(nythera::files::formatUnixTimestamp(nowSec - 120, relative, nowSec) == "2 minutes ago");
    assert(nythera::files::formatUnixTimestamp(nowSec - 7200, relative, nowSec) == "2 hours ago");
    assert(
        nythera::files::formatUnixTimestamp(nowSec - 5 * 86400, relative, nowSec) == "5 days ago"
    );
    assert(nythera::files::formatUnixTimestamp(nowSec + 180, relative, nowSec) == "In 3 minutes");

    const FileDisplayFormat iso{.dateFormat = DateTimeFormat::Iso};
    assert(nythera::files::formatUnixTimestamp(nowSec, iso, nowSec) == "2026-06-15 12:00");

    const FileDisplayFormat locale{.dateFormat = DateTimeFormat::Locale};
    assert(!nythera::files::formatUnixTimestamp(nowSec, locale, nowSec).empty());

    const FileDisplayFormat custom{
        .dateFormat = DateTimeFormat::Custom,
        .customDateFormat = "%Y/%m/%d"
    };
    assert(nythera::files::formatUnixTimestamp(nowSec, custom, nowSec) == "2026/06/15");

    const FileDisplayFormat customInvalid{
        .dateFormat = DateTimeFormat::Custom,
        .customDateFormat = "   "
    };
    assert(
        nythera::files::formatUnixTimestamp(nowSec, customInvalid, nowSec) == "2026-06-15 12:00"
    );

    FileEntry entry{
        .name = "sample.bin",
        .absPath = "/tmp/sample.bin",
        .size = 1500,
        .created = static_cast<std::uint64_t>(nowSec),
        .hasCreated = true,
    };
    const FileDisplayFormat decimalCustom{
        .sizeUnits = SizeUnitFormat::Decimal,
        .dateFormat = DateTimeFormat::Custom,
        .customDateFormat = "%Y/%m/%d",
    };
    assert(
        FileEntryRow::columnText(entry, FileColumn::Size, std::nullopt, {}, true, decimalCustom)
        == "1.5 kB"
    );
    assert(
        FileEntryRow::columnText(entry, FileColumn::Created, std::nullopt, {}, true, decimalCustom)
        == "2026/06/15"
    );
  }
}
