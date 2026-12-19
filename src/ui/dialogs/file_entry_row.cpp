#include "ui/dialogs/file_entry_row.h"

#include "core/files/directory_scanner.h"
#include "core/files/display_text.h"
#include "core/files/file_display_format.h"
#include "core/input/key_modifiers.h"
#include "i18n/i18n.h"
#include "render/core/color.h"
#include "render/core/renderer.h"
#include "render/core/thumbnail_service.h"
#include "time/time_format.h"
#include "ui/builders.h"
#include "ui/controls/image.h"
#include "ui/controls/input.h"
#include "ui/controls/label.h"
#include "ui/dialogs/file_entry_appearance.h"
#include "ui/dialogs/file_icon.h"
#include "ui/palette.h"
#include "ui/style.h"
#include "ui/views/table_header.h"
#include "ui/views/table_row_viewport.h"

#include <algorithm>
#include <cmath>
#include <gio/gio.h>
#include <memory>
#include <sstream>
#include <xkbcommon/xkbcommon-keysyms.h>

namespace {

  using filemanager::columnIndex;
  using filemanager::FileColumn;

  [[nodiscard]] int quantizedThumbnailTargetPx(float logicalSize, float renderScale) {
    const float scale = renderScale > 0.0F ? renderScale : 1.0F;
    const int needed = std::max(1, static_cast<int>(std::ceil(logicalSize * scale)));
    constexpr std::array<int, 8> kBuckets{32, 64, 96, 128, 192, 256, 384, 512};
    for (int bucket : kBuckets) {
      if (bucket >= needed) {
        return bucket;
      }
    }
    return kBuckets.back();
  }

} // namespace

FileEntryRow::FileEntryRow(float scale, float iconSize, ThumbnailService* thumbnails)
    : m_scale(scale),
      m_rowHeight(
          std::max(32.0F * scale, (iconSize > 0.0F ? iconSize : 22.0F * scale) + 10.0F * scale)
      ),
      m_iconSize(iconSize > 0.0F ? iconSize : 22.0F * scale),
      m_thumbnails(thumbnails) {
  setPropagateEvents(true);
  setOnClick([this](const InputArea::PointerData&) {
    if (m_boundIndex != static_cast<std::size_t>(-1) && m_onClick) {
      m_onClick(m_boundIndex);
    }
  });
  setOnMotion([this](const InputArea::PointerData&) {
    if (m_boundIndex != static_cast<std::size_t>(-1) && m_onMotion) {
      m_onMotion(m_boundIndex);
    }
  });
  setOnEnter([this](const InputArea::PointerData&) {
    if (m_boundIndex != static_cast<std::size_t>(-1) && m_onEnter) {
      m_onEnter(m_boundIndex);
    }
  });
  setOnLeave([this] {
    if (m_boundIndex != static_cast<std::size_t>(-1) && m_onLeave) {
      m_onLeave(m_boundIndex);
    }
  });

  auto background = ui::box({
      .radius = Style::scaledRadiusMd(scale),
  });
  m_background = static_cast<Box*>(addChild(std::move(background)));

  auto viewport = std::make_unique<ui::TableRowViewport>(
      Style::spaceSm * scale,
      Style::spaceXs * scale,
      Style::spaceSm * scale
  );
  m_viewport = static_cast<ui::TableRowViewport*>(addChild(std::move(viewport)));
  m_row = m_viewport->strip();

  for (const auto column : filemanager::kFileColumns) {
    const auto index = columnIndex(column);
    auto cell = std::make_unique<Flex>();
    cell->setAlign(FlexAlign::Center);
    cell->setClipChildren(true);
    const bool visible = column <= FileColumn::Modified;
    cell->setVisible(visible);
    cell->setParticipatesInLayout(visible);
    m_cells[index] = static_cast<Flex*>(m_row->addChild(std::move(cell)));
    if (column == FileColumn::Name)
      continue;
    const float width = filemanager::FileColumns{}[column] * scale;
    m_cells[index]->setMinWidth(width);
    m_cells[index]->setMaxWidth(width);
    auto label = ui::label({
        .fontSize = Style::fontSizeCaption * scale,
        .maxLines = 1,
        .textAlign = column == FileColumn::Type ? TextAlign::Start : TextAlign::End,
        .flexGrow = 1.0F,
    });
    m_columnLabels[index] = static_cast<Label*>(m_cells[index]->addChild(std::move(label)));
  }

  auto* nameCell = m_cells[columnIndex(FileColumn::Name)];
  nameCell->setFlexGrow(1.0F);
  nameCell->setGap(Style::spaceSm * scale);
  auto icon = std::make_unique<FileIcon>();
  icon->setGlyphSize(m_iconSize);
  m_icon = static_cast<FileIcon*>(nameCell->addChild(std::move(icon)));
  auto image = ui::image({.fit = ImageFit::Contain, .visible = false});
  m_image = static_cast<Image*>(nameCell->addChild(std::move(image)));
  // The thumbnail and file icon share the same artwork slot.

  auto name = ui::label({
      .fontSize = Style::fontSizeBody * scale,
      .maxLines = 1,
      .flexGrow = 1.0F,
  });
  m_name = static_cast<Label*>(nameCell->addChild(std::move(name)));

  auto editor = std::make_unique<Input>();
  m_editor = editor.get();
  m_editor->setControlHeight(28.0F * scale);
  m_editor->setHorizontalPadding(4.0F * scale);
  m_editor->setVisible(false);
  m_editor->setParticipatesInLayout(false);
  m_editor->setFlexGrow(1.0F);
  nameCell->addChild(std::move(editor));

  setVisible(false);
}

FileEntryRow::~FileEntryRow() { releaseThumbnail(); }

void FileEntryRow::releaseThumbnail() {
  if (m_thumbnails != nullptr && !m_thumbnailPath.empty() && m_thumbnailTargetPx > 0)
    m_thumbnails->release(m_thumbnailPath, m_thumbnailTargetPx, m_thumbnailDiskCache);
  m_thumbnailPath.clear();
  m_thumbnailTargetPx = 0;
}

void FileEntryRow::refreshThumbnail(Renderer& renderer) {
  const auto handle = m_thumbnails != nullptr && !m_thumbnailPath.empty() && m_thumbnailTargetPx > 0
      ? m_thumbnails->peek(m_thumbnailPath, m_thumbnailTargetPx, m_thumbnailDiskCache)
      : TextureHandle{};
  showThumbnail(renderer, handle);
}

void FileEntryRow::showThumbnail(Renderer& renderer, TextureHandle handle) {
  if (handle.id != 0)
    m_image->setExternalTexture(renderer, handle);
  else if (m_image->visible())
    m_image->clear(renderer);
  m_image->setVisible(handle.id != 0);
  m_icon->setVisible(handle.id == 0);
}

void FileEntryRow::setCallbacks(
    IndexCallback onClick,
    IndexCallback onMotion,
    IndexCallback onEnter,
    IndexCallback onLeave
) {
  m_onClick = std::move(onClick);
  m_onMotion = std::move(onMotion);
  m_onEnter = std::move(onEnter);
  m_onLeave = std::move(onLeave);
}

void FileEntryRow::setColumns(
    std::span<const FileColumn> columns,
    const filemanager::FileColumns& widths
) {
  if (!m_columnsConfigured) {
    const auto leftAlign = Style::rtl() ? TextAlign::End : TextAlign::Start;
    m_name->setTextAlign(leftAlign);
    for (const auto column : filemanager::kFileColumns) {
      m_cells[columnIndex(column)]->setMirrorInRtl(false);
      if (auto* label = m_columnLabels[columnIndex(column)]) {
        label->setFontSize(
            (Style::fontSizeCaption + filemanager::kMetadataFontSizeIncrease) * m_scale
        );
        label->setTextAlign(leftAlign);
      }
    }
  }
  const bool orderChanged = !std::ranges::equal(columns, m_columns);
  if (orderChanged) {
    m_columns.assign(columns.begin(), columns.end());
    for (auto column : filemanager::kFileColumns) {
      auto* cell = m_cells[columnIndex(column)];
      const bool visible = std::ranges::contains(columns, column);
      cell->setVisible(visible);
      cell->setParticipatesInLayout(visible);
    }
    for (auto column : columns)
      m_row->addChild(m_row->removeChild(m_cells[columnIndex(column)]));
  }
  for (auto column : columns) {
    auto* cell = m_cells[columnIndex(column)];
    const float width = widths[column] * m_scale;
    const bool updateInset = (orderChanged || !m_columnsConfigured) && column != FileColumn::Name;
    if (updateInset) {
      const float inset =
          ui::tableColumnTextInset(column == columns.back(), Style::spaceSm) * m_scale;
      ui::TableRowViewport::configureCell(*cell, width, inset);
    } else {
      cell->setClipChildren(true);
      cell->setMirrorInRtl(false);
      cell->setFlexGrow(0.0F);
      cell->setMinWidth(width);
      cell->setMaxWidth(width);
    }
  }
  m_columnsConfigured = true;
}

void FileEntryRow::setColumns(std::span<const Cell> columns) {
  std::vector<FileColumn> standard;
  filemanager::FileColumns widths;
  std::size_t extraCount = 0;
  for (const auto& cell : columns) {
    if (cell.column) {
      standard.push_back(*cell.column);
      widths[*cell.column] = cell.width;
    } else {
      ++extraCount;
    }
  }
  setColumns(standard, widths);

  std::vector<Flex*> extra;
  for (const auto& child : m_row->children()) {
    auto* cell = static_cast<Flex*>(child.get());
    if (!std::ranges::contains(m_cells, cell))
      extra.push_back(cell);
  }
  while (extra.size() > extraCount) {
    m_row->removeChild(extra.back());
    extra.pop_back();
  }
  while (extra.size() < extraCount) {
    auto cell = std::make_unique<Flex>();
    cell->setAlign(FlexAlign::Center);
    cell->setClipChildren(true);
    cell->setMirrorInRtl(false);
    cell->addChild(
        ui::label({
            .fontSize = (Style::fontSizeCaption + filemanager::kMetadataFontSizeIncrease) * m_scale,
            .maxLines = 1,
            .textAlign = Style::rtl() ? TextAlign::End : TextAlign::Start,
            .flexGrow = 1.0F,
        })
    );
    extra.push_back(static_cast<Flex*>(m_row->addChild(std::move(cell))));
  }

  std::vector<Flex*> order;
  std::size_t nextExtra = 0;
  for (const auto& column : columns) {
    auto* cell = column.column ? m_cells[columnIndex(*column.column)] : extra[nextExtra++];
    if (!column.column) {
      const float inset =
          ui::tableColumnTextInset(&column == &columns.back(), Style::spaceSm) * m_scale;
      ui::TableRowViewport::configureCell(*cell, column.width * m_scale, inset);
      auto* label = static_cast<Label*>(cell->children().front().get());
      label->setFontFeatures(column.numeric ? "tnum" : "");
      label->setText(column.text);
    } else if (column.column != FileColumn::Name) {
      const auto inset =
          ui::tableColumnTextInset(&column == &columns.back(), Style::spaceSm) * m_scale;
      cell->setPadding(0.0F, 0.0F, 0.0F, inset);
    }
    order.push_back(cell);
  }
  std::vector<Node*> current;
  for (const auto& child : m_row->children())
    if (child->visible())
      current.push_back(child.get());
  if (!std::ranges::equal(current, order))
    for (auto* cell : order)
      m_row->addChild(m_row->removeChild(cell));
}

void FileEntryRow::setColumnSidePadding(float padding) {
  m_viewport->setSidePadding(padding * m_scale);
}

void FileEntryRow::setColumnViewport(Renderer& renderer, float contentWidth, float scrollOffset) {
  m_viewport->applyViewport(renderer, contentWidth, m_rowHeight, scrollOffset);
}

std::string FileEntryRow::columnText(
    const FileEntry& entry,
    FileColumn column,
    std::optional<std::uint64_t> folderItems,
    std::string_view searchLocation,
    bool configuredColumns,
    const nythera::files::FileDisplayFormat& displayFormat
) {
  switch (column) {
  case FileColumn::Name:
    return filemanager::sanitizeFilenameForDisplay(entry.name);
  case FileColumn::Size:
    if (!entry.isDir)
      return nythera::files::formatByteSize(entry.size, displayFormat.sizeUnits, false);
    if (!configuredColumns)
      return i18n::tr("ui.dialogs.file.entry.folder");
    return folderItems
        ? i18n::trp("ui.dialogs.file.entry.folder-items", static_cast<long>(*folderItems))
        : "—";
  case FileColumn::Modified:
    return nythera::files::formatFileTimestamp(entry.mtime, displayFormat);
  case FileColumn::Type: {
    g_autofree char* description =
        entry.type.empty() ? nullptr : g_content_type_get_description(entry.type.c_str());
    return description ? description : (entry.type.empty() ? "—" : entry.type);
  }
  case FileColumn::Created:
    if (!searchLocation.empty())
      return std::string(searchLocation);
    if (entry.hasCreated)
      return nythera::files::formatUnixTimestamp(
          static_cast<std::int64_t>(entry.created),
          displayFormat
      );
    return "—";
  case FileColumn::Accessed:
    if (entry.hasAccessed)
      return nythera::files::formatUnixTimestamp(
          static_cast<std::int64_t>(entry.accessed),
          displayFormat
      );
    return "—";
  }
  return {};
}

void FileEntryRow::bind(
    Renderer& renderer,
    const FileEntry& entry,
    std::size_t index,
    float width,
    bool selected,
    bool hovered,
    bool disabled,
    std::optional<std::uint64_t> folderItems,
    bool cut,
    std::optional<std::string> protectedThumbnail,
    bool focused
) {
  m_boundIndex = index;
  if (!m_editPath.empty() && m_editPath != entry.absPath.string())
    endInlineEdit(m_editPath);
  m_selected = selected;
  m_hovered = hovered;
  m_disabled = disabled;
  m_cut = cut;
  m_focused = focused;
  setVisible(true);
  setEnabled(true);
  setSize(width, m_rowHeight);
  m_background->setSize(width, m_rowHeight);
  m_viewport->setSize(width, m_rowHeight);
  m_row->setSize(width, m_rowHeight);

  const bool thumbnailEligible = m_manageThumbnail
      && m_allowThumbnailsAndMetadata
      && !entry.isDir
      && DirectoryScanner::isThumbnailPath(entry.absPath);
  const bool thumbnailDiskCache = !protectedThumbnail.has_value();
  const std::string nextPath = thumbnailEligible
      ? std::move(protectedThumbnail).value_or(entry.absPath.string())
      : std::string();
  const int nextTargetPx =
      nextPath.empty() ? 0 : quantizedThumbnailTargetPx(m_iconSize, renderer.renderScale());
  if (m_thumbnailPath != nextPath || m_thumbnailTargetPx != nextTargetPx) {
    releaseThumbnail();
    m_thumbnailDiskCache = thumbnailDiskCache;
    m_thumbnailPath = nextPath;
    m_thumbnailTargetPx = nextTargetPx;
    if (!m_thumbnailPath.empty() && m_thumbnailTargetPx > 0 && m_thumbnails != nullptr)
      (void)m_thumbnails->acquire(m_thumbnailPath, m_thumbnailTargetPx, m_thumbnailDiskCache);
  }

  m_icon->setAllowFilesystemQueries(m_allowThumbnailsAndMetadata);
  m_icon->setFile(entry.absPath, entry.isDir);
  if (!m_allowThumbnailsAndMetadata)
    m_icon->setSymlinkState(entry.isSymlink, false);
  m_image->setSize(m_iconSize, m_iconSize);
  refreshThumbnail(renderer);
  filemanager::setFileEntryName(
      *m_name,
      columnText(entry, FileColumn::Name, folderItems),
      entry.isSymlink
  );
  m_hidden = filemanager::isHiddenFileName(entry.name);
  for (auto column : m_columns) {
    if (auto* label = m_columnLabels[columnIndex(column)]) {
      if (m_columnsConfigured)
        label->setFontFeatures(
            filemanager::fileColumnUsesTabularNumerals(column, false) ? "tnum" : ""
        );
      label->setText(
          columnText(entry, column, folderItems, {}, m_columnsConfigured, m_displayFormat)
      );
    }
  }

  applyVisualState();
  layout(renderer);
}

InputArea* FileEntryRow::beginInlineEdit(
    const std::string& path,
    const std::string& name,
    std::function<void(const std::string&)> submit,
    std::function<void()> cancel,
    bool isDir
) {
  m_editPath = path;
  m_name->setVisible(false);
  m_name->setParticipatesInLayout(false);
  m_editor->setVisible(true);
  m_editor->setParticipatesInLayout(true);
  m_editor->setValue(name);
  m_editor->setOnSubmit(submit);
  // The standalone file manager does not install the shell's Validate matcher.
  m_editor->setOnKeyEvent([this,
                           submit = std::move(submit),
                           cancel = std::move(cancel)](std::uint32_t sym, std::uint32_t modifiers) {
    const std::uint32_t activeMods =
        modifiers & (KeyMod::Ctrl | KeyMod::Shift | KeyMod::Alt | KeyMod::Super);
    if ((sym == XKB_KEY_Return || sym == XKB_KEY_KP_Enter) && activeMods == 0U) {
      const auto value = m_editor->value();
      submit(value);
      return true;
    }
    if (sym != XKB_KEY_Escape || activeMods != 0U)
      return false;
    cancel();
    return true;
  });
  const auto extension = isDir ? std::string::npos : name.rfind('.');
  if (extension != std::string::npos && extension > 0)
    m_editor->selectRange(0, extension);
  else
    m_editor->selectAll();
  return m_editor->inputArea();
}

void FileEntryRow::endInlineEdit(const std::string& path) {
  if (m_editPath != path)
    return;
  m_editPath.clear();
  m_editor->setVisible(false);
  m_editor->setParticipatesInLayout(false);
  m_name->setVisible(true);
  m_name->setParticipatesInLayout(true);
}

void FileEntryRow::clear() {
  releaseThumbnail();
  m_boundIndex = static_cast<std::size_t>(-1);
  m_selected = false;
  m_hovered = false;
  m_disabled = false;
  m_cut = false;
  m_focused = false;
  if (m_image)
    m_image->setOpacity(1.0F);
  setVisible(false);
}

void FileEntryRow::setVisualState(
    bool selected,
    bool hovered,
    bool disabled,
    bool cut,
    bool focused
) {
  if (m_selected == selected
      && m_hovered == hovered
      && m_disabled == disabled
      && m_cut == cut
      && m_focused == focused) {
    return;
  }
  m_selected = selected;
  m_hovered = hovered;
  m_disabled = disabled;
  m_cut = cut;
  m_focused = focused;
  applyVisualState();
}

void FileEntryRow::setSelectionRoles(ColorRole background, ColorRole foreground) {
  setSelectionColors(colorSpecFromRole(background), colorSpecFromRole(foreground));
}

void FileEntryRow::setSelectionColors(ColorSpec background, ColorSpec foreground) {
  m_selectedBackground = background;
  m_selectedForeground = foreground;
  applyVisualState();
}

void FileEntryRow::setSearchLocation(std::string_view location) {
  auto* label = m_columnLabels[columnIndex(filemanager::kSearchLocationSlot)];
  label->setTextAlign(m_columnsConfigured && Style::rtl() ? TextAlign::End : TextAlign::Start);
  label->setEllipsize(TextEllipsize::End);
  label->setFontFeatures("");
  label->setText(location);
}

void FileEntryRow::applyVisualState() {
  const Color bg = m_selected ? resolveColorSpec(m_selectedBackground)
      : m_hovered             ? colorForRole(ColorRole::Hover)
                              : clearColor();
  const Color fg = m_selected ? resolveColorSpec(m_selectedForeground)
      : m_hovered             ? colorForRole(ColorRole::OnHover)
                              : colorForRole(ColorRole::OnSurface);
  const Color sub = m_selected ? resolveColorSpec(m_selectedForeground)
      : m_hovered              ? colorForRole(ColorRole::OnHover)
                               : colorForRole(ColorRole::OnSurfaceVariant);
  const float alpha = m_cut ? 0.5F : (m_disabled ? 0.55F : 1.0F);
  const float iconNameAlpha =
      filemanager::fileEntryIconNameAlpha(m_hidden, m_selected, m_hovered, m_disabled, m_cut);

  m_background->setFill(bg);
  m_background->setBorder(
      m_focused ? focusRingColorSpec() : clearColorSpec(),
      m_focused ? Style::focusRingWidth : 0.0F
  );
  m_icon->setColor(withAlpha(fg, iconNameAlpha));
  if (m_image)
    m_image->setOpacity(iconNameAlpha);
  m_name->setColor(withAlpha(fg, iconNameAlpha));
  for (auto* label : m_columnLabels)
    if (label)
      label->setColor(withAlpha(sub, alpha));
  for (const auto& child : m_row->children())
    if (!std::ranges::contains(m_cells, static_cast<Flex*>(child.get())))
      static_cast<Label*>(child->children().front().get())->setColor(withAlpha(sub, alpha));
}
