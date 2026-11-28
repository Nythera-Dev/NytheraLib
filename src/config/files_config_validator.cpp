#include "config/files_config_validator.h"

#include "config/config_types.h"
#include "core/files/directory_scanner.h"
#include "filemanager/file_columns.h"
#include "render/core/color.h"
#include "ui/palette.h"
#include "util/string_utils.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace nythera::config {

  namespace {
    namespace fs = std::filesystem;

    bool validColumnWidths(std::string_view text) {
      std::size_t count = 0;
      while (count < filemanager::kFileColumns.size()) {
        const auto comma = text.find(',');
        const auto token = text.substr(0, comma);
        if (token.empty())
          return false;
        const auto index = count++;
        float value = 0.0F;
        const auto [end, error] = std::from_chars(token.data(), token.data() + token.size(), value);
        if (error != std::errc{}
            || end != token.data() + token.size()
            || !std::isfinite(value)
            || value < 0.0F
            || (value == 0.0F && index != 0)
            || value > 10000.0F)
          return false;
        if (comma == std::string_view::npos)
          return count == filemanager::kDefaultFileColumns.size() || count == filemanager::kFileColumns.size();
        text.remove_prefix(comma + 1);
      }
      return false;
    }

    bool validColumnLayout(std::string_view text) {
      std::array<bool, filemanager::kFileColumns.size()> seen{};
      for (std::size_t i = 0; i < filemanager::kFileColumns.size(); ++i) {
        const auto comma = text.find(',');
        auto token = text.substr(0, comma);
        const bool visible = !token.starts_with('-');
        if (!visible)
          token.remove_prefix(1);
        const auto found = std::ranges::find(filemanager::kFileColumnLabels, token);
        if (found == filemanager::kFileColumnLabels.end()
            || (comma == std::string_view::npos) != (i + 1 == filemanager::kFileColumns.size()))
          return false;
        const auto index = static_cast<std::size_t>(found - filemanager::kFileColumnLabels.begin());
        if (seen[index] || (!visible && filemanager::kFileColumns[index] == filemanager::FileColumn::Name))
          return false;
        seen[index] = true;
        if (comma != std::string_view::npos)
          text.remove_prefix(comma + 1);
      }
      return true;
    }

    bool validSearchColumnLayout(std::string_view text) {
      const auto location = text.find("Location");
      if (location == std::string_view::npos || text.contains("Created"))
        return false;
      std::string normalized(text);
      normalized.replace(location, sizeof("Location") - 1, "Created");
      if (!validColumnLayout(normalized))
        return false;
      return normalized.contains("-Accessed");
    }

    bool validPreference(std::string_view key, const toml::node& node) {
      if (key == "search_grid_view"
          || key == "search_sort_descending"
          || key == "auto_save_folder_view"
          || key == "grid_view"
          || key == "show_hidden"
          || key == "folders_first"
          || key == "hidden_last"
          || key == "sort_descending"
          || key == "show_menu_bar"
          || key == "always_show_tab_bar"
          || key == "open_tabs_in_background"
          || key == "readline_shortcuts"
          || key == "fzf_search"
          || key == "avoid_redundant_extraction_folders"
          || key == "restore_tabs"
          || key == "remember_window_geometry"
          || key == "confirm_close_multiple_tabs"
          || key == "confirm_close_active_operations"
          || key == "animations_enabled"
          || key == "haze_enabled"
          || key == "show_places_personal"
          || key == "show_places_devices"
          || key == "show_places_network"
          || key == "show_places_capacity"
          || key == "recent_activity_enabled"
          || key == "show_recent_sidebar"
          || key == "show_frequent_locations") {
        return node.is_boolean();
      }
      if (key == "startup_location") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "home" || *value == "last" || *value == "custom");
      }
      if (key == "external_open_mode") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "new_tab" || *value == "new_window");
      }
      if (key == "branding_mode") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "full" || *value == "glyph" || *value == "off");
      }
      if (key == "new_tab_location") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "current" || *value == "home" || *value == "custom" || *value == "startup");
      }
      if (key == "new_tab_position") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "end" || *value == "after_current");
      }
      if (key == "middle_click_folder") {
        const auto value = node.value_exact<std::string_view>();
        return value
            && (*value == "background_tab" || *value == "foreground_tab" || *value == "new_window" || *value == "none");
      }
      if (key == "click_activation") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "double" || *value == "single");
      }
      if (key == "address_bar_mode") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "breadcrumbs" || *value == "full_path");
      }
      if (key == "recent_retention") {
        const auto value = node.value_exact<std::string_view>();
        return value && (*value == "7d" || *value == "30d" || *value == "90d" || *value == "indefinite");
      }
      if (key == "startup_custom_path" || key == "new_tab_custom_path") {
        const auto value = node.value_exact<std::string_view>();
        return value && (value->empty() || fs::path(*value).is_absolute());
      }
      if (key == "font_family" || key == "icon_theme") {
        const auto value = node.value_exact<std::string_view>();
        return value && !StringUtils::trim(*value).empty();
      }
      if (key == "animation_speed") {
        const auto value = node.value<double>();
        return value && std::isfinite(*value) && *value >= 0.25 && *value <= 4.0;
      }
      if (key == "frequent_locations_count") {
        const auto value = node.value_exact<std::int64_t>();
        return value && *value >= 1 && *value <= 20;
      }
      if (key == "preview_mode" || key == "thumbnail_policy") {
        const auto value = node.value_exact<std::string_view>();
        return value
            && (key == "preview_mode" ? *value == "full" || *value == "information" || *value == "hidden"
                                      : *value == "never" || *value == "local" || *value == "all");
      }
      if (key == "thumbnail_max_file_mib" || key == "thumbnail_cache_mib") {
        const auto value = node.value_exact<std::int64_t>();
        return value
            && (key == "thumbnail_max_file_mib" ? *value >= 1 && *value <= 64 : *value >= 16 && *value <= 8192);
      }
      if (key == "search_default_mode") {
        constexpr std::array<std::string_view, 7> modes{"contiguous", "fuzzy", "starts_with", "ends_with",
                                                        "exclude",    "exact", "none"};
        const auto value = node.value_exact<std::string_view>();
        return value && std::ranges::contains(modes, *value);
      }
      if (key == "sort_field" || key == "admin_inactivity_timeout_seconds") {
        const auto value = node.value_exact<std::int64_t>();
        return value && (key == "sort_field" ? *value >= 0 && *value <= 5 : *value >= 60 && *value <= 3600);
      }
      if (key == "search_sort_field") {
        constexpr std::array fields{
            FileDialogSortField::Name, FileDialogSortField::Size, FileDialogSortField::Modified,
            FileDialogSortField::Type, FileDialogSortField::Location
        };
        const auto value = node.value_exact<std::int64_t>();
        return value && std::ranges::any_of(fields, [&](auto field) { return *value == static_cast<int>(field); });
      }
      if (key == "list_side_padding") {
        const auto value = node.value<double>();
        return value && std::isfinite(*value) && *value >= 0.0 && *value <= 48.0;
      }
      if (key == "view_scale" || key == "list_view_scale" || key == "grid_view_scale" || key == "search_view_scale") {
        const auto value = node.value<double>();
        return value
            && std::isfinite(*value)
            && *value >= static_cast<double>(0.8)
            && *value <= static_cast<double>(1.8);
      }
      const bool widthsKey = key == "list_column_widths" || key == "search_column_widths";
      if (widthsKey || key == "list_column_layout" || key == "search_column_layout") {
        const auto text = node.value_exact<std::string_view>();
        if (!text)
          return false;
        if (widthsKey)
          return validColumnWidths(*text);
        return key == "search_column_layout" ? validSearchColumnLayout(*text) : validColumnLayout(*text);
      }
      if (key == "place_order" || key == "hidden_mounts") {
        const auto* array = node.as_array();
        return array && (array->empty() || array->is_homogeneous(toml::node_type::string));
      }
      return false;
    }

    std::optional<ConfigKeyPath> invalidFolderView(const toml::node& node) {
      const auto* folders = node.as_table();
      if (!folders)
        return ConfigKeyPath{"files", "folder_views"};

      constexpr std::array<std::string_view, 7> standard{"home",  "desktop",  "documents", "downloads",
                                                         "music", "pictures", "videos"};
      constexpr std::array<std::string_view, 11> fields{"grid_view",          "show_hidden",      "folders_first",
                                                        "hidden_last",        "sort_field",       "sort_descending",
                                                        "list_view_scale",    "grid_view_scale",  "list_column_widths",
                                                        "list_column_layout", "list_side_padding"};
      for (const auto& [id, entry] : *folders) {
        ConfigKeyPath path{"files", "folder_views", std::string(id.str())};
        const auto* view = entry.as_table();
        const fs::path directory(id.str());
        const bool normalizedAbsolute = directory.is_absolute()
            && directory.lexically_normal().native() == id.str()
            && (directory == directory.root_path() || directory.has_filename());
        if (!view || (!std::ranges::contains(standard, id.str()) && !normalizedAbsolute))
          return path;
        for (const auto& [key, value] : *view) {
          if (!std::ranges::contains(fields, key.str()) || !validPreference(key.str(), value)) {
            path.emplace_back(key.str());
            return path;
          }
        }
      }
      return std::nullopt;
    }

    std::optional<ConfigKeyPath> invalidSavedPlace(const toml::node& node) {
      const auto* places = node.as_table();
      if (places == nullptr) {
        return ConfigKeyPath{"files", "saved_places"};
      }
      for (const auto& [id, entry] : *places) {
        const ConfigKeyPath record{"files", "saved_places", std::string(id.str())};
        const auto* place = entry.as_table();
        if (place == nullptr || id.str().empty()) {
          return record;
        }
        for (const auto& [key, value] : *place) {
          bool valid = false;
          if (key == "path") {
            const auto path = value.value_exact<std::string>();
            valid = path && fs::path(*path).is_absolute();
          } else if (key == "label") {
            valid = value.is_string();
          } else if (key == "order") {
            valid = value.value_exact<std::int64_t>().value_or(-1) >= 0;
          }
          if (!valid) {
            auto member = record;
            member.emplace_back(key.str());
            return member;
          }
        }
        if (!place->contains("path") || !place->contains("label")) {
          return record;
        }
      }
      return std::nullopt;
    }

    bool validTransparencyMode(toml::node_view<const toml::node> node) {
      const auto name = node.value_exact<std::string_view>();
      for (const auto& option : kPanelTransparencyModes) {
        if (name && *name == option.key) {
          return true;
        }
      }
      return false;
    }

    bool validThemeHexColor(std::string_view text) {
      if (text.empty() || text.front() != '#') {
        return false;
      }
      if (text.size() != 4 && text.size() != 5 && text.size() != 7 && text.size() != 9) {
        return false;
      }
      Color parsed;
      return tryParseHexColor(text, parsed);
    }

    std::optional<ConfigKeyPath> invalidThemeColors(const toml::node& node) {
      const auto* colors = node.as_table();
      if (colors == nullptr) {
        return ConfigKeyPath{"theme", "colors"};
      }
      for (const auto& [key, value] : *colors) {
        if (!colorRoleFromToken(key.str())) {
          return ConfigKeyPath{"theme", "colors", std::string(key.str())};
        }
        const auto text = value.value_exact<std::string_view>();
        if (!text || !validThemeHexColor(*text)) {
          return ConfigKeyPath{"theme", "colors", std::string(key.str())};
        }
      }
      return std::nullopt;
    }
  } // namespace

  std::optional<ConfigurationProblem> validateFilesConfiguration(const SourcedMergeResult& loaded) {
    if (!loaded.config.firstError.empty()) {
      return ConfigurationProblem{loaded.config.firstErrorOrigin, loaded.config.firstError};
    }

    const auto invalid = [&](const ConfigKeyPath& path, std::string message) {
      if (const auto* source = loaded.sources.winner(path)) {
        return ConfigurationProblem{source->origin, std::move(message)};
      }
      return ConfigurationProblem{{}, std::move(message)};
    };

    for (const auto& [section, node] : loaded.config.merged) {
      const auto* table = node.as_table();
      if (table == nullptr || (section != "files" && section != "theme")) {
        return invalid({std::string(section.str())}, std::format("Invalid Files section '{}'", section.str()));
      }
      for (const auto& [key, value] : *table) {
        if (section == "files" && (key == "saved_places" || key == "folder_views")) {
          if (const auto path = key == "saved_places" ? invalidSavedPlace(value) : invalidFolderView(value)) {
            std::string name;
            for (const auto& segment : *path) {
              name = schema::joinPath(name, segment);
            }
            return invalid(*path, std::format("Invalid Files setting '{}'", name));
          }
          continue;
        }
        if (section == "theme" && key == "colors") {
          if (const auto path = invalidThemeColors(value)) {
            std::string name;
            for (const auto& segment : *path) {
              name = schema::joinPath(name, segment);
            }
            return invalid(*path, std::format("Invalid Files setting '{}'", name));
          }
          continue;
        }
        bool valid = false;
        if (section == "files") {
          valid = validPreference(key.str(), value);
        } else if (key == "transparency_mode") {
          valid = validTransparencyMode(toml::node_view(&value));
        } else if (key == "inherit_shell") {
          valid = value.is_boolean();
        } else if (key == "theme_file") {
          const auto path = value.value_exact<std::string_view>();
          valid = path && (path->empty() || fs::path(*path).is_absolute());
        }
        if (!valid) {
          return invalid(
              {std::string(section.str()), std::string(key.str())},
              std::format("Invalid Files setting '{}.{}'", section.str(), key.str())
          );
        }
      }
    }

    return std::nullopt;
  }

} // namespace nythera::config
