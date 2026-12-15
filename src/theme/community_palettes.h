#pragma once

#include "theme/palette_download.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace nythera::theme {

  struct AvailablePalette {
    struct PreviewMode {
      std::string surface;
      std::vector<std::string> accents;
    };

    struct Preview {
      PreviewMode dark;
      PreviewMode light;
    };

    std::string name;
    std::string md5;
    // Family name from the palette's optional "base"; palettes sharing it group in pickers.
    std::string base;
    Preview preview = {};
  };

  class CommunityPaletteService {
  public:
    using ReadyCallback = std::function<void()>;

    explicit CommunityPaletteService(PaletteDownload download = {});

    CommunityPaletteService(const CommunityPaletteService&) = delete;
    CommunityPaletteService& operator=(const CommunityPaletteService&) = delete;

    void setReadyCallback(ReadyCallback callback);
    void sync();

  private:
    PaletteDownload m_download;
    ReadyCallback m_readyCallback;
    // Replacing this token also invalidates a deferred completion from a previous sync.
    std::shared_ptr<bool> m_request;
  };

  std::vector<AvailablePalette> availableCommunityPalettes();

  // Catalog-declared MD5 of the named palette's downloaded JSON, or empty if the
  // palette is absent from the cached catalog or the catalog omits a checksum.
  std::string communityPaletteCatalogMd5(std::string_view name);

  std::filesystem::path communityPaletteCacheDir();
  std::filesystem::path communityPaletteCachePath(std::string_view name);
  std::string communityPaletteDownloadUrl(std::string_view name);

} // namespace nythera::theme
