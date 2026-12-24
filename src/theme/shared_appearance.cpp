#include "theme/shared_appearance.h"

#include "config/application_paths.h"
#include "config/schema/appearance_schema.h"
#include "config/schema/engine.h"
#include "config/state_store.h"
#include "core/log.h"
#include "theme/custom_palettes.h"
#include "util/string_utils.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <optional>
#include <utility>
#include <vector>

namespace nythera::theme {

  namespace {
    namespace fs = std::filesystem;
    using namespace nythera::config;

    constexpr Logger kLog("shared-appearance");
    constexpr auto kWatchMask = IN_CLOSE_WRITE
        | IN_CREATE
        | IN_DELETE
        | IN_MOVED_TO
        | IN_MOVED_FROM
        | IN_ATTRIB
        | IN_DELETE_SELF
        | IN_MOVE_SELF;

    bool hasDocuments(const fs::path& directory, std::string_view excluded = {}) {
      if (directory.empty()) {
        return false;
      }
      std::error_code ec;
      for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        if (path.extension() == ".toml" && path.filename() != excluded && it->is_regular_file(ec)) {
          return true;
        }
      }
      return false;
    }

    // Interpret legacy appearance values in memory. Only Shell migrates a profile on disk.
    void readLegacyAppearance(toml::table& root) {
      if (auto* location = root["location"].as_table();
          location && !location->contains("custom_schedule")) {
        const auto& loc = *location;
        if (!loc["sunset"].value_or(std::string_view{}).empty()
            && !loc["sunrise"].value_or(std::string_view{}).empty()
            && !loc["auto_locate"].value_or(false)
            && loc["address"].value_or(std::string_view{}).empty()
            && !(loc["latitude"].is_number() && loc["longitude"].is_number())) {
          location->insert("custom_schedule", true);
        }
      }
      if (auto* theme = root["theme"].as_table()) {
        const auto custom =
            StringUtils::toLower((*theme)["custom_palette"].value_or(std::string_view{}));
        if ((*theme)["source"].value_or(std::string_view{}) == "custom"
            && (custom == "scarlet-protocol" || custom == "scarlet protocol")) {
          theme->insert_or_assign("source", "builtin");
          theme->insert_or_assign("builtin", "nythera");
          theme->erase("custom_palette");
        }
      }
    }

    template <typename T>
    void readSection(
        const toml::table& root,
        std::string_view name,
        T& value,
        const nythera::config::schema::Schema<T>& schema,
        nythera::config::schema::Diagnostics& diagnostics
    ) {
      if (const auto* section = root[name].as_table()) {
        nythera::config::schema::readInto(*section, value, schema, name, diagnostics);
      }
    }

    ShadowConfig readShadow(const toml::node_view<const toml::node>& node) {
      ShadowConfig result;
      if (const auto* table = node.as_table()) {
        if (const auto direction = (*table)["direction"].value_exact<std::string_view>()) {
          for (const auto& option : kShadowDirections) {
            if (*direction == option.key) {
              result.direction = option.value;
              break;
            }
          }
        }
        if (const auto alpha = (*table)["alpha"].value<float>(); alpha && std::isfinite(*alpha)) {
          result.alpha = std::clamp(*alpha, 0.0F, 1.0F);
        }
      }
      return result;
    }

    std::optional<fs::path> nearestExistingDirectory(fs::path path) {
      std::error_code ec;
      while (!path.empty() && !fs::is_directory(path, ec)) {
        ec.clear();
        const fs::path parent = path.parent_path();
        if (parent == path) {
          return std::nullopt;
        }
        path = parent;
      }
      if (path.empty()) {
        return std::nullopt;
      }
      return path;
    }

  } // namespace

  SourcedMergeResult loadSharedAppearanceSources() {
    const fs::path shell = FileUtils::applicationConfigDir("shell");
    const fs::path root = FileUtils::configDir();
    const fs::path shared = FileUtils::sharedThemeConfigPath();
    const fs::path state = FileUtils::stateDir();
    const fs::path sidecar = state.empty() ? fs::path{} : state / "settings.toml";
    std::error_code ec;
    const bool hasSidecar = !sidecar.empty() && fs::exists(sidecar, ec);
    const bool legacy = !hasDocuments(shell) && (hasDocuments(root, "theme.toml") || hasSidecar);
    std::vector<fs::path> bases;
    if (!legacy && !shared.empty()) {
      bases.push_back(shared);
    }
    auto loaded =
        mergeConfigWithSources((legacy ? root : shell).string(), {}, bases, "nythera/shell");
    auto& config = loaded.config;
    if (!shell.empty()) {
      loaded.watchPaths.push_back(shell);
    }
    if (!root.empty()) {
      loaded.watchPaths.push_back(root);
    }
    if (!sidecar.empty()) {
      loaded.watchPaths.push_back(sidecar);
    }
    if (!shared.empty()) {
      loaded.watchPaths.push_back(shared);
    }
    if (legacy && hasSidecar) {
      try {
        deepMerge(config.merged, toml::parse_file(sidecar.string()));
        config.loadedFiles.push_back(sidecar);
      } catch (const toml::parse_error& e) {
        config.firstError = e.description();
        config.firstErrorOrigin = parseErrorOrigin(e, sidecar);
      }
    }
    readLegacyAppearance(config.merged);

    // Resolve state independently. A split state file wins even during a legacy config read.
    if (!state.empty()) {
      const fs::path split = state / "shell";
      const auto stateFile = split / "state.toml";
      const bool legacyState =
          legacy && !fs::exists(stateFile, ec) && !fs::exists(split / ".setup-complete", ec);
      StateStore store;
      store.setPath(legacyState ? state / "state.toml" : stateFile);
      store.loadReadOnly(false);
      loaded.watchPaths.push_back(stateFile);
      if (legacyState) {
        loaded.watchPaths.push_back(store.path());
      }
      for (const auto* key : {"default", "last"}) {
        if (const auto value = store.stringValue("wallpaper", key); value && !value->empty()) {
          const toml::table overrides{
              {"wallpaper", toml::table{{key, toml::table{{"path", *value}}}}}
          };
          deepMerge(config.merged, overrides);
        }
      }
    }
    return loaded;
  }

  std::string sharedAppearanceWallpaperPath(const toml::table& root) {
    for (const auto* key : {"last", "default"}) {
      if (auto path = root["wallpaper"][key]["path"].value<std::string>(); path && !path->empty()) {
        return FileUtils::expandUserPath(*path).string();
      }
    }
    return {};
  }

  SharedAppearance::SharedAppearance() { reload(false); }

  void SharedAppearance::setExtraWatchFile(std::filesystem::path path) {
    if (m_extraWatchFile == path) {
      return;
    }
    m_extraWatchFile = std::move(path);
    const auto loaded = loadSharedAppearanceSources();
    updateWatches(loaded);
  }

  void SharedAppearance::scheduleReload(bool extraFileChanged) {
    m_pendingExtraFileChange = m_pendingExtraFileChange || extraFileChanged;
    m_reloadTimer.start(std::chrono::milliseconds(150), [this] { reload(true); });
  }

  void SharedAppearance::checkReload() {
    if (m_inotify.fd() < 0) {
      return;
    }
    bool changed = false;
    bool extraChanged = false;
    const std::string extraName =
        m_extraWatchFile.empty() ? std::string{} : m_extraWatchFile.filename().string();
    m_inotify.drain([&](const inotify_event* event) {
      if ((event->mask & IN_IGNORED) != 0) {
        return;
      }
      if ((event->mask & IN_Q_OVERFLOW) != 0) {
        changed = true;
        extraChanged = !m_extraWatchFile.empty();
        return;
      }
      const auto watch = m_watches.find(event->wd);
      if (watch == m_watches.end()) {
        return;
      }
      if ((event->mask & (IN_DELETE_SELF | IN_MOVE_SELF)) != 0) {
        changed = true;
        return;
      }
      if (event->len == 0) {
        return;
      }
      const std::string_view name(event->name);
      if (watch->second.names.contains(std::string(name))
          || (watch->second.scanToml && name.ends_with(".toml"))) {
        changed = true;
        if (!extraName.empty() && name == extraName) {
          extraChanged = true;
        }
      }
    });
    if (changed) {
      scheduleReload(extraChanged);
    }
  }

  void SharedAppearance::reload(bool notify) {
    const bool extraChanged = std::exchange(m_pendingExtraFileChange, false);
    const auto loaded = loadSharedAppearanceSources();
    if (!loaded.config.firstError.empty()) {
      updateWatches(loaded);
      kLog.warn("Retaining previous shared appearance: {}", loaded.config.firstError);
      return;
    }

    ThemeConfig theme;
    LocationConfig location;
    AccessibilityConfig accessibility;
    ShadowConfig shadow;
    nythera::config::schema::Diagnostics diagnostics;
    try {
      readSection(loaded.config.merged, "theme", theme, schema::themeSchema(), diagnostics);
      readSection(
          loaded.config.merged,
          "location",
          location,
          schema::locationSchema(),
          diagnostics
      );
      readSection(
          loaded.config.merged,
          "accessibility",
          accessibility,
          schema::accessibilitySchema(),
          diagnostics
      );
      shadow = readShadow(loaded.config.merged["shell"]["shadow"]);
    } catch (const std::exception& error) {
      updateWatches(loaded);
      kLog.warn("Retaining previous shared appearance: {}", error.what());
      return;
    }
    if (diagnostics.hasFatalErrors()) {
      updateWatches(loaded);
      return;
    }
    for (const auto& entry : diagnostics.entries) {
      if (entry.severity == schema::Diagnostics::Severity::Warning) {
        kLog.warn("{}", entry.describe());
      }
    }

    const bool loadedConfig = !loaded.config.loadedFiles.empty();
    const std::string wallpaper = sharedAppearanceWallpaperPath(loaded.config.merged);
    const bool appearanceChanged = m_theme != theme
        || m_location != location
        || m_accessibility != accessibility
        || m_shadow != shadow
        || m_paletteWallpaperPath != wallpaper
        || m_hasLoadedConfig != loadedConfig
        || extraChanged;

    m_theme = std::move(theme);
    m_location = std::move(location);
    m_accessibility = accessibility;
    m_shadow = shadow;
    m_paletteWallpaperPath = wallpaper;
    m_hasLoadedConfig = loadedConfig;
    m_mergedConfig = loaded.config.merged;

    updateWatches(loaded);

    if (loadedConfig && !notify) {
      kLog.info("Loaded shared appearance settings");
    }
    if (notify && m_onReload) {
      m_onReload(appearanceChanged, m_mergedConfig);
    }
  }

  void SharedAppearance::updateWatches(const SourcedMergeResult& loaded) {
    decltype(m_watches) next;
    const auto add = [&](const fs::path& target, bool directory) {
      if (target.empty()) {
        return;
      }
      const auto parent = nearestExistingDirectory(directory ? target : target.parent_path());
      if (!parent) {
        return;
      }
      const auto descriptor = m_inotify.watch(*parent, kWatchMask);
      if (!descriptor) {
        return;
      }
      auto& watch = next[*descriptor];
      const auto relative = target.lexically_relative(*parent);
      if (directory && (relative.empty() || relative == ".")) {
        watch.scanToml = true;
      } else if (!relative.empty()) {
        watch.names.insert(relative.begin()->string());
      }
    };
    // Keep watching the link name as well as its target across atomic replacements.
    for (const auto& path : loaded.watchPaths) {
      if (path.empty()) {
        continue;
      }
      std::error_code ec;
      add(path, false);
      if (fs::is_directory(path, ec)) {
        add(path, true);
      }
      const auto target = fs::read_symlink(path, ec);
      if (!ec) {
        add((path.parent_path() / target).lexically_normal(), false);
      }
    }
    for (const auto& path : loaded.config.loadedFiles) {
      add(path, false);
    }
    for (const auto& dir : loaded.config.includeDirs) {
      add(dir, true);
    }
    if (m_theme.source == PaletteSource::Custom && !m_theme.customPalette.empty()) {
      add(customPalettePath(m_theme.customPalette), false);
    }
    if (!m_extraWatchFile.empty()) {
      add(m_extraWatchFile, false);
    }
    for (const auto& [descriptor, watch] : m_watches) {
      if (!next.contains(descriptor)) {
        m_inotify.unwatch(descriptor);
      }
    }
    m_watches = std::move(next);
  }

} // namespace nythera::theme
