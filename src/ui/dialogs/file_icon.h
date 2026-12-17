#pragma once

#include "core/files/resource_paths.h"
#include "filemanager/directory_metadata.h"
#include "ui/controls/icon_presentation.h"
#include "ui/dialogs/file_artwork.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <filesystem>
#include <functional>
#include <gio/gio.h>
#include <memory>
#include <mutex>
#include <vector>

// Shared file artwork for native file views. All theme inheritance and lookup
// caching belongs to IconResolver; Image owns renderer-compatible texture data.
class FileIcon final : public IconPresentation {
  friend class FileIconTestAccess;

public:
  using DirectoryIconCompletion = std::function<void(std::vector<std::string>)>;
  using DirectoryIconProvider =
      std::function<void(const std::filesystem::path&, std::uint64_t, DirectoryIconCompletion)>;

  // The provider owns application-specific precedence. Its ordered names are
  // tried before normal file artwork; installing it suppresses Lib's standalone
  // .directory reader, including when the provider returns no association.
  static void setDirectoryIconProvider(DirectoryIconProvider provider) {
    s_directoryIconProvider = std::move(provider);
  }

  // Disable per-directory association lookups for protected or virtual paths.
  // GIO artwork queries remain governed independently by setAllowFilesystemQueries.
  void setDirectoryIconLookupEnabled(bool enabled) {
    if (m_directoryIconLookupEnabled == enabled)
      return;
    m_directoryIconLookupEnabled = enabled;
    if (!enabled)
      updateRegistryMembership();
    ++m_metadataGeneration;
    m_directoryIconCandidates.clear();
    m_metadataIcon.clear();
    m_metadataChecked = false;
    m_directoryAssociationPending = enabled;
    applyIconPriority();
    markLayoutDirty();
  }

  static void invalidateDirectoryMetadata() {
    s_directoryMetadataGeneration.fetch_add(1, std::memory_order_relaxed);
    if (s_directoryInvalidationPosted.exchange(true))
      return;
    g_idle_add_full(
        G_PRIORITY_DEFAULT,
        [](gpointer) {
          s_directoryInvalidationPosted.store(false);
          std::scoped_lock lock(s_directoryIconsMutex);
          for (auto* icon : s_directoryIcons) {
            if (icon != nullptr)
              icon->refreshDirectoryAssociation();
          }
          return G_SOURCE_REMOVE;
        },
        nullptr,
        nullptr
    );
  }
  ~FileIcon() override {
    unregisterDirectoryIcon();
    *m_alive = false;
    if (m_metadataCancel)
      g_cancellable_cancel(m_metadataCancel.get());
    if (m_artworkCancel)
      g_cancellable_cancel(m_artworkCancel.get());
  }
  FileIcon() = default;
  void setAllowFilesystemQueries(bool allow) {
    if (m_allowFilesystemQueries == allow)
      return;
    m_allowFilesystemQueries = allow;
    if (!m_allowFilesystemQueries) {
      if (m_metadataCancel)
        g_cancellable_cancel(m_metadataCancel.get());
      m_metadataCancel.reset();
      if (m_artworkCancel)
        g_cancellable_cancel(m_artworkCancel.get());
      m_artworkCancel.reset();
      m_metadataIcon.clear();
      applyIconPriority();
      m_loaded = false;
      markLayoutDirty();
    }
  }
  [[nodiscard]] bool allowFilesystemQueries() const noexcept { return m_allowFilesystemQueries; }
  void setSymlinkState(bool symlink, bool broken = false) {
    if (m_symlink == symlink && m_broken == broken)
      return;
    m_symlink = symlink;
    m_broken = broken;
    updateRegistryMembership();
    if (m_symlink && m_directoryIconLookupEnabled) {
      ++m_metadataGeneration;
      m_directoryIconCandidates.clear();
      m_metadataChecked = false;
      queryDirectoryAssociation();
    }
    m_loaded = false;
    markLayoutDirty();
  }
  void setFile(const std::filesystem::path& path, bool directory) {
    if (m_path == path && m_directory == directory)
      return;
    m_path = path;
    m_directory = directory;
    m_directoryMetadataGeneration = s_directoryMetadataGeneration.load(std::memory_order_relaxed);
    if (m_metadataCancel)
      g_cancellable_cancel(m_metadataCancel.get());
    m_metadataCancel.reset();
    if (m_artworkCancel)
      g_cancellable_cancel(m_artworkCancel.get());
    m_artworkCancel.reset();
    m_loaded = false;
    m_iconNames.clear();
    m_baseIconNames.clear();
    m_hasProvidedNames = false;
    m_normalArtworkLoaded = false;
    m_symlink = false;
    m_broken = false;
    ++m_artworkGeneration;
    ++m_metadataGeneration;
    m_metadataChecked = false;
    m_metadataIcon.clear();
    m_directoryIconCandidates.clear();
    m_directoryAssociationPending = false;
    updateRegistryMembership();
    if (!m_path.empty()) {
      const auto guessed = guessFileArtwork(m_path, m_directory);
      if (!m_hasProvidedNames && m_fallbackGlyph.empty())
        m_baseIconNames = guessed.names;
      applyIconPriority();
      if (m_allowFilesystemQueries)
        queryArtworkAsync();
    }
    if ((directory || m_symlink) && m_directoryIconLookupEnabled)
      queryDirectoryAssociation();
    markLayoutDirty();
  }
  void setThemedIconNames(std::vector<std::string> names) override {
    m_baseIconNames = std::move(names);
    m_hasProvidedNames = !m_baseIconNames.empty();
    applyIconPriority();
    m_loaded = false;
    markLayoutDirty();
  }

private:
  const char* defaultGlyph() const override {
    const bool trash =
        m_hasProvidedNames && !m_iconNames.empty() && m_iconNames.front().starts_with("user-trash");
    const bool home =
        m_hasProvidedNames && !m_iconNames.empty() && m_iconNames.front() == "user-home";
    return trash ? "trash" : home ? "home" : m_directory && !m_broken ? "folder" : "file";
  }

  void doLayout(Renderer& renderer) override {
    if (m_directoryAssociationPending) {
      m_directoryAssociationPending = false;
      updateRegistryMembership();
      if ((m_directory || m_symlink) && m_directoryIconLookupEnabled)
        queryDirectoryAssociation();
    }
    const auto metadataGeneration = s_directoryMetadataGeneration.load(std::memory_order_relaxed);
    if (m_directoryMetadataGeneration != metadataGeneration) {
      m_directoryMetadataGeneration = metadataGeneration;
      if (m_metadataCancel)
        g_cancellable_cancel(m_metadataCancel.get());
      m_metadataCancel.reset();
      m_metadataIcon.clear();
      m_metadataChecked = false;
      m_directoryIconCandidates.clear();
      applyIconPriority();
      m_normalArtworkLoaded = false;
      m_loaded = false;
      if ((m_directory || m_symlink) && m_directoryIconLookupEnabled)
        queryDirectoryAssociation();
    }
    if (!m_loaded && !m_normalArtworkLoaded && m_baseIconNames.empty()) {
      const auto artwork = m_path.empty()
          ? FileArtwork{.names = {m_directory ? "folder" : "text-x-generic"}}
          : guessFileArtwork(m_path, m_directory);
      if (!m_hasProvidedNames && m_fallbackGlyph.empty())
        m_baseIconNames = artwork.names;
      applyIconPriority();
    }
    static const std::string chainArtwork = paths::sharedAssetPath("symlink-chain.svg").string();
    const std::string_view emblemArtwork =
        m_symlink && !m_broken ? std::string_view(chainArtwork) : std::string_view{};
    setEmblem(m_symlink ? (m_broken ? "link-off" : "link") : "", m_broken, emblemArtwork);
    IconPresentation::doLayout(renderer);
  }
  void applyArtworkResult(
      std::uint64_t generation,
      const std::filesystem::path& path,
      FileArtwork artwork
  ) {
    if (m_artworkGeneration != generation || m_path != path)
      return;
    m_symlink = artwork.symlink;
    m_broken = artwork.broken;
    updateRegistryMembership();
    if (m_symlink && m_directoryIconLookupEnabled && !m_metadataChecked)
      queryDirectoryAssociation();
    if (!m_hasProvidedNames && m_fallbackGlyph.empty())
      m_baseIconNames = std::move(artwork.names);
    m_normalArtworkLoaded = true;
    applyIconPriority();
    m_loaded = false;
    markLayoutDirty();
  }
  void queryArtworkAsync() {
    if (m_path.empty())
      return;
    const auto generation = m_artworkGeneration;
    const auto path = m_path;
    const bool directory = m_directory;
    std::weak_ptr<bool> alive = m_alive;
    if (s_artworkQueryHook) {
      auto complete = [this, alive, generation, path](FileArtwork artwork) {
        const auto locked = alive.lock();
        if (!locked || !*locked)
          return;
        applyArtworkResult(generation, path, std::move(artwork));
      };
      if (s_artworkQueryHook(path, directory, std::move(complete)))
        return;
    }

    struct ArtworkRequest {
      FileIcon* icon;
      std::weak_ptr<bool> alive;
      std::uint64_t generation;
      std::filesystem::path path;
      bool directory;
      std::shared_ptr<GCancellable> cancel;
    };
    m_artworkCancel = std::shared_ptr<GCancellable>(g_cancellable_new(), g_object_unref);
    auto* data = new ArtworkRequest{this, alive, generation, path, directory, m_artworkCancel};
    GFile* file = path.string().starts_with("trash:/") ? g_file_new_for_uri(path.c_str())
                                                       : g_file_new_for_path(path.c_str());
    constexpr const char* attributes =
        "standard::icon,standard::type,standard::is-symlink,standard::content-type";
    g_file_query_info_async(
        file,
        attributes,
        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
        G_PRIORITY_DEFAULT,
        data->cancel.get(),
        [](GObject* source, GAsyncResult* result, gpointer userData) {
          std::unique_ptr<ArtworkRequest> req(static_cast<ArtworkRequest*>(userData));
          GError* error = nullptr;
          GFileInfo* info = g_file_query_info_finish(G_FILE(source), result, &error);
          const bool cancelled = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) != FALSE;
          g_clear_error(&error);
          const auto locked = req->alive.lock();
          if (cancelled
              || !locked
              || !*locked
              || req->icon->m_artworkGeneration != req->generation
              || req->icon->m_path != req->path) {
            g_clear_object(&info);
            return;
          }
          const bool symlink = info != nullptr
              && g_file_info_has_attribute(info, G_FILE_ATTRIBUTE_STANDARD_IS_SYMLINK)
              && g_file_info_get_is_symlink(info);
          if (!symlink) {
            FileArtwork artwork =
                artworkFromFileInfo(info, req->path, req->directory, false, false);
            g_clear_object(&info);
            req->icon->applyArtworkResult(req->generation, req->path, std::move(artwork));
            return;
          }
          g_clear_object(&info);
          constexpr const char* followAttrs =
              "standard::icon,standard::type,standard::is-symlink,standard::content-type";
          auto* followReq = req.release();
          g_file_query_info_async(
              G_FILE(source),
              followAttrs,
              G_FILE_QUERY_INFO_NONE,
              G_PRIORITY_DEFAULT,
              followReq->cancel.get(),
              [](GObject* followSource, GAsyncResult* followResult, gpointer followData) {
                std::unique_ptr<ArtworkRequest> follow(static_cast<ArtworkRequest*>(followData));
                GError* followErr = nullptr;
                GFileInfo* targetInfo =
                    g_file_query_info_finish(G_FILE(followSource), followResult, &followErr);
                const bool followCancelled =
                    g_error_matches(followErr, G_IO_ERROR, G_IO_ERROR_CANCELLED) != FALSE;
                g_clear_error(&followErr);
                const auto followLocked = follow->alive.lock();
                if (followCancelled
                    || !followLocked
                    || !*followLocked
                    || follow->icon->m_artworkGeneration != follow->generation
                    || follow->icon->m_path != follow->path) {
                  g_clear_object(&targetInfo);
                  return;
                }
                const bool broken = targetInfo == nullptr
                    || gFileInfoTypeOrUnknown(targetInfo) == G_FILE_TYPE_SYMBOLIC_LINK;
                const bool isDir =
                    !broken && gFileInfoTypeOrUnknown(targetInfo) == G_FILE_TYPE_DIRECTORY;
                FileArtwork artwork =
                    artworkFromFileInfo(targetInfo, follow->path, isDir, true, broken);
                g_clear_object(&targetInfo);
                follow->icon
                    ->applyArtworkResult(follow->generation, follow->path, std::move(artwork));
              },
              followReq
          );
        },
        data
    );
    g_object_unref(file);
  }
  void queryDirectoryMetadata() {
    if (m_metadataChecked
        || !m_allowFilesystemQueries
        || m_path.empty()
        || m_path.string().starts_with("trash:/"))
      return;
    m_metadataChecked = true;
    struct Request {
      FileIcon* icon;
      std::weak_ptr<bool> alive;
      std::uint64_t generation;
      std::filesystem::path directory;
      std::shared_ptr<GCancellable> cancel;
      std::uint64_t directoryGeneration;
    };
    struct StreamRequest {
      Request request;
      GFileInputStream* stream;
      std::array<char, 65537> contents{};
    };
    m_metadataCancel = std::shared_ptr<GCancellable>(g_cancellable_new(), g_object_unref);
    auto* data = new Request{
        this,
        m_alive,
        m_metadataGeneration,
        m_path,
        m_metadataCancel,
        s_directoryMetadataGeneration.load(std::memory_order_relaxed)
    };
    GFile* file = g_file_new_for_path((m_path / ".directory").c_str());
    g_file_query_info_async(
        file,
        G_FILE_ATTRIBUTE_STANDARD_SIZE "," G_FILE_ATTRIBUTE_STANDARD_TYPE,
        G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS,
        G_PRIORITY_DEFAULT,
        data->cancel.get(),
        [](GObject* source, GAsyncResult* result, gpointer userData) {
          std::unique_ptr<Request> queryRequest(static_cast<Request*>(userData));
          GError* error = nullptr;
          GFileInfo* info = g_file_query_info_finish(G_FILE(source), result, &error);
          const bool bounded = isBoundedDirectoryMetadataFile(info);
          g_clear_object(&info);
          g_clear_error(&error);
          if (!bounded)
            return;
          g_file_read_async(
              G_FILE(source),
              G_PRIORITY_DEFAULT,
              queryRequest->cancel.get(),
              [](GObject* metadataFile, GAsyncResult* readResult, gpointer readData) {
                std::unique_ptr<Request> openRequest(static_cast<Request*>(readData));
                GError* readError = nullptr;
                auto* stream = g_file_read_finish(G_FILE(metadataFile), readResult, &readError);
                g_clear_error(&readError);
                if (!stream)
                  return;
                auto* streamRequest = new StreamRequest{*openRequest, stream, {}};
                g_input_stream_read_all_async(
                    G_INPUT_STREAM(stream),
                    streamRequest->contents.data(),
                    streamRequest->contents.size(),
                    G_PRIORITY_DEFAULT,
                    openRequest->cancel.get(),
                    [](GObject* input, GAsyncResult* bytesResult, gpointer streamData) {
                      std::unique_ptr<StreamRequest> readRequest(
                          static_cast<StreamRequest*>(streamData)
                      );
                      gsize length = 0;
                      GError* bytesError = nullptr;
                      const bool read = g_input_stream_read_all_finish(
                          G_INPUT_STREAM(input),
                          bytesResult,
                          &length,
                          &bytesError
                      );
                      g_clear_error(&bytesError);
                      const auto alive = readRequest->request.alive.lock();
                      auto* icon = readRequest->request.icon;
                      if (alive
                          && *alive
                          && icon->m_metadataGeneration == readRequest->request.generation
                          && readRequest->request.directoryGeneration
                              == s_directoryMetadataGeneration.load(std::memory_order_relaxed)
                          && icon->m_path == readRequest->request.directory
                          && read
                          && length <= 65536) {
                        if (const auto metadataIcon = filemanager::directoryMetadataIcon(
                                readRequest->contents.data(),
                                length
                            )) {
                          auto names = filemanager::directoryMetadataIconNames(
                              readRequest->contents.data(),
                              length,
                              icon->m_baseIconNames.empty()
                                  ? std::vector<std::string>{"folder", "text-x-generic"}
                                  : icon->m_baseIconNames
                          );
                          icon->m_metadataIcon = *metadataIcon;
                          icon->m_iconNames = std::move(names);
                          icon->m_loaded = false;
                          icon->markLayoutDirty();
                        }
                      }
                      // Transfer ownership before forming call arguments: argument
                      // evaluation order must not release readRequest before dereferencing it.
                      auto* closingRequest = readRequest.release();
                      g_input_stream_close_async(
                          G_INPUT_STREAM(closingRequest->stream),
                          G_PRIORITY_DEFAULT,
                          nullptr,
                          [](GObject* closing, GAsyncResult* closeResult, gpointer closeData) {
                            std::unique_ptr<StreamRequest> closeRequest(
                                static_cast<StreamRequest*>(closeData)
                            );
                            GError* closeError = nullptr;
                            g_input_stream_close_finish(
                                G_INPUT_STREAM(closing),
                                closeResult,
                                &closeError
                            );
                            g_clear_error(&closeError);
                            g_object_unref(closeRequest->stream);
                          },
                          closingRequest
                      );
                    },
                    streamRequest
                );
              },
              new Request(*queryRequest)
          );
        },
        data
    );
    g_object_unref(file);
  }
  void applyIconPriority() {
    if (!m_directoryIconCandidates.empty()) {
      m_iconNames = m_directoryIconCandidates;
      m_iconNames.insert(m_iconNames.end(), m_baseIconNames.begin(), m_baseIconNames.end());
      return;
    }
    m_iconNames = s_directoryIconProvider
        ? m_baseIconNames
        : filemanager::prioritizeDirectoryMetadataIcon(m_metadataIcon, m_baseIconNames);
  }
  void queryDirectoryAssociation() {
    const bool hasProvider = static_cast<bool>(s_directoryIconProvider);
    if (m_metadataChecked
        || !(m_directory || (hasProvider && m_symlink))
        || m_path.empty()
        || m_path.string().starts_with("trash:/"))
      return;
    if (hasProvider) {
      m_metadataChecked = true;
      const auto generation = m_metadataGeneration;
      const auto path = m_path;
      std::weak_ptr<bool> alive = m_alive;
      struct ProviderResult {
        FileIcon* icon;
        std::weak_ptr<bool> alive;
        std::filesystem::path path;
        std::uint64_t generation;
        std::vector<std::string> names;
      };
      s_directoryIconProvider(
          path,
          generation,
          [this, alive, path, generation](std::vector<std::string> names) {
            auto* result = new ProviderResult{this, alive, path, generation, std::move(names)};
            g_idle_add_full(
                G_PRIORITY_DEFAULT,
                [](gpointer data) {
                  auto* result = static_cast<ProviderResult*>(data);
                  const auto locked = result->alive.lock();
                  auto* icon = result->icon;
                  if (!locked
                      || !*locked
                      || icon->m_metadataGeneration != result->generation
                      || icon->m_path != result->path)
                    return G_SOURCE_REMOVE;
                  icon->m_directoryIconCandidates = std::move(result->names);
                  icon->applyIconPriority();
                  icon->m_loaded = false;
                  icon->markLayoutDirty();
                  return G_SOURCE_REMOVE;
                },
                result,
                [](gpointer data) { delete static_cast<ProviderResult*>(data); }
            );
          }
      );
      return;
    }
    queryDirectoryMetadata();
  }
  void refreshDirectoryAssociation() {
    const auto generation = s_directoryMetadataGeneration.load(std::memory_order_relaxed);
    if (m_directoryMetadataGeneration == generation)
      return;
    if (!(m_directory || (s_directoryIconProvider && m_symlink)) || !m_directoryIconLookupEnabled)
      return;
    if (m_metadataCancel)
      g_cancellable_cancel(m_metadataCancel.get());
    m_metadataCancel.reset();
    ++m_metadataGeneration;
    m_directoryMetadataGeneration = generation;
    m_directoryIconCandidates.clear();
    m_metadataIcon.clear();
    m_metadataChecked = false;
    applyIconPriority();
    queryDirectoryAssociation();
    m_loaded = false;
    markLayoutDirty();
  }
  void updateRegistryMembership() {
    const bool shouldRegister = (m_directory || (m_symlink && s_directoryIconProvider))
        && m_directoryIconLookupEnabled
        && static_cast<bool>(s_directoryIconProvider);
    if (shouldRegister == m_registeredDirectoryIcon)
      return;
    std::scoped_lock lock(s_directoryIconsMutex);
    if (shouldRegister) {
      s_directoryIcons.push_back(this);
    } else {
      std::erase(s_directoryIcons, this);
    }
    m_registeredDirectoryIcon = shouldRegister;
  }
  void unregisterDirectoryIcon() {
    if (!m_registeredDirectoryIcon)
      return;
    std::scoped_lock lock(s_directoryIconsMutex);
    std::erase(s_directoryIcons, this);
    m_registeredDirectoryIcon = false;
  }
  std::filesystem::path m_path;
  std::vector<std::string> m_baseIconNames;
  bool m_directory = false;
  bool m_hasProvidedNames = false;
  bool m_normalArtworkLoaded = false;
  bool m_symlink = false;
  bool m_broken = false;
  bool m_allowFilesystemQueries = true;
  bool m_directoryIconLookupEnabled = true;
  bool m_registeredDirectoryIcon = false;
  bool m_directoryAssociationPending = false;
  std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
  std::shared_ptr<GCancellable> m_metadataCancel;
  std::shared_ptr<GCancellable> m_artworkCancel;
  std::uint64_t m_artworkGeneration = 0;
  std::uint64_t m_metadataGeneration = 0;
  std::uint64_t m_directoryMetadataGeneration = 0;
  bool m_metadataChecked = false;
  std::string m_metadataIcon;
  std::vector<std::string> m_directoryIconCandidates;
  inline static std::atomic_uint64_t s_directoryMetadataGeneration{0};
  inline static std::atomic_bool s_directoryInvalidationPosted{false};
  inline static std::mutex s_directoryIconsMutex;
  inline static std::vector<FileIcon*> s_directoryIcons;
  inline static DirectoryIconProvider s_directoryIconProvider;
  inline static std::function<
      bool(const std::filesystem::path&, bool, std::function<void(FileArtwork)>)>
      s_artworkQueryHook;
};
