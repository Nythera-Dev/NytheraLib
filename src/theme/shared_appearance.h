#pragma once

#include "config/appearance.h"
#include "config/config_merge.h"
#include "core/inotify/inotify.h"
#include "core/timer_manager.h"
#include "core/toml.h"

#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>

namespace nythera::theme {

  // Discovers and merges shared theme configuration, Shell appearance config (with legacy
  // fallback and in-memory normalisation), and Shell wallpaper state.
  [[nodiscard]] nythera::config::SourcedMergeResult loadSharedAppearanceSources();
  [[nodiscard]] std::string sharedAppearanceWallpaperPath(const toml::table& root);

  // Watches shared theme configuration (~/.config/nythera/shared/theme.toml), Shell config
  // (~/.config/nythera/shell/*.toml), Shell wallpaper state (~/.local/state/nythera/shell/
  // state.toml), active custom palette files, and an optional application theme file.
  //
  // Retains the previous valid configuration on parse/schema errors and debounces file events.
  class SharedAppearance final : public AppearanceProvider {
  public:
    using ReloadCallback = std::function<void(bool appearanceChanged, const toml::table& merged)>;

    SharedAppearance();
    ~SharedAppearance() override = default;

    SharedAppearance(const SharedAppearance&) = delete;
    SharedAppearance& operator=(const SharedAppearance&) = delete;

    void setReloadCallback(ReloadCallback callback) { m_onReload = std::move(callback); }
    void setExtraWatchFile(std::filesystem::path path);

    [[nodiscard]] bool hasLoadedConfig() const noexcept { return m_hasLoadedConfig; }
    [[nodiscard]] const toml::table& mergedConfig() const noexcept { return m_mergedConfig; }
    [[nodiscard]] int watchFd() const noexcept { return m_inotify.fd(); }
    void checkReload();
    void forceReload() { reload(true); }

    [[nodiscard]] const ThemeConfig& themeConfig() const override { return m_theme; }
    [[nodiscard]] const LocationConfig& locationConfig() const override { return m_location; }
    [[nodiscard]] const AccessibilityConfig& accessibilityConfig() const override {
      return m_accessibility;
    }
    [[nodiscard]] const ShadowConfig& shadowConfig() const override { return m_shadow; }
    [[nodiscard]] std::string getPaletteWallpaperPath() const override {
      return m_paletteWallpaperPath;
    }

  private:
    void reload(bool notify = false);
    void updateWatches(const nythera::config::SourcedMergeResult& loaded);
    void scheduleReload(bool extraFileChanged);

    struct Watch {
      std::set<std::string> names;
      bool scanToml = false;
    };

    std::map<int, Watch> m_watches;
    Inotify m_inotify;
    Timer m_reloadTimer;
    ReloadCallback m_onReload;
    std::filesystem::path m_extraWatchFile;
    toml::table m_mergedConfig;
    ThemeConfig m_theme;
    LocationConfig m_location;
    AccessibilityConfig m_accessibility;
    ShadowConfig m_shadow;
    std::string m_paletteWallpaperPath;
    bool m_hasLoadedConfig = false;
    bool m_pendingExtraFileChange = false;
  };

} // namespace nythera::theme
