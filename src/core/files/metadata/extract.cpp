#include "core/files/metadata/extract.h"

#include "core/files/metadata/capabilities.h"

#include <algorithm>
#include <array>
#include <fcntl.h>
#include <format>
#include <fstream>
#include <gio/gunixmounts.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>
#include <utility>

namespace nythera::metadata {
  namespace {
    std::string metadataMime(const std::filesystem::path& path, const std::string& mime) {
      return path.extension() == ".y4m" ? "video/x-yuv4mpeg" : mime;
    }

    constexpr auto revisionAttributes = "standard::type,standard::size,unix::device,unix::inode,"
                                        "time::modified,time::modified-nsec,time::modified-usec,"
                                        "time::changed,time::changed-nsec,time::changed-usec,"
                                        "id::file,id::filesystem,etag::value";
    constexpr auto attributes =
        "standard::type,standard::size,standard::content-type,standard::symlink-target,"
        "unix::device,unix::inode,unix::mode,owner::user,owner::group,"
        "time::modified,time::modified-nsec,time::modified-usec,"
        "time::changed,time::changed-nsec,time::changed-usec,id::file,id::filesystem,"
        "etag::value,trash::orig-path,trash::deletion-date,metadata::download-uri,xattr::xdg.origin.url";
    std::string driveFor(dev_t device) {
      std::error_code error;
      auto sys = std::filesystem::canonical(std::format("/sys/dev/block/{}:{}", major(device), minor(device)), error);
      if (error)
        return {};
      if (std::filesystem::exists(sys / "partition", error))
        sys = sys.parent_path();
      // Resolve a single physical slave for stacked block devices.
      for (;;) {
        std::filesystem::directory_iterator slave(sys / "slaves", error);
        if (error || slave == std::filesystem::directory_iterator{})
          break;
        const auto child = slave->path();
        if ((slave.increment(error), slave != std::filesystem::directory_iterator{}) || error)
          return {};
        sys = std::filesystem::canonical(child, error);
        if (error)
          return {};
        if (std::filesystem::exists(sys / "partition", error))
          sys = sys.parent_path();
      }
      int rotational = 0;
      std::ifstream(sys / "queue/rotational") >> rotational;
      return rotational == 1 ? sys.string() : std::string{};
    }
    struct FileDescriptor {
      int value;
      ~FileDescriptor() {
        if (value >= 0)
          close(value);
      }
    };

    int stageRemote(GFile* file, GCancellable* cancel) {
      // Native-path decoders need random access. Bound the private temporary copy.
      constexpr std::size_t maxBytes = 64 * 1024 * 1024;
      g_autoptr(GFileInputStream) stream = g_file_read(file, cancel, nullptr);
      if (!stream)
        return -1;
      g_autofree char* name = nullptr;
      FileDescriptor temp{g_file_open_tmp("nythera-metadata-XXXXXX", &name, nullptr)};
      if (temp.value < 0)
        return -1;
      if (unlink(name) < 0)
        return -1;
      std::array<char, 65536> buffer{};
      std::size_t total = 0;
      for (;;) {
        const auto bytes = g_input_stream_read(G_INPUT_STREAM(stream), buffer.data(), buffer.size(), cancel, nullptr);
        if (bytes < 0 || g_cancellable_is_cancelled(cancel))
          return -1;
        if (bytes == 0)
          return std::exchange(temp.value, -1);
        total += static_cast<std::size_t>(bytes);
        if (total > maxBytes)
          return -1;
        for (ssize_t offset = 0; offset < bytes;) {
          const auto written = write(temp.value, buffer.data() + offset, static_cast<std::size_t>(bytes - offset));
          if (written < 0 && errno == EINTR)
            continue;
          if (written <= 0)
            return -1;
          offset += written;
        }
      }
    }

  } // namespace

  // Text normalization adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
  void putText(Values& values, Role role, std::string_view text) {
    if (text.empty() || text == "N/A")
      return;
    g_autofree char* valid =
        g_utf8_make_valid(text.data(), static_cast<gssize>(std::min<std::size_t>(text.size(), 2048)));
    std::string result;
    unsigned count = 0;
    for (const char* p = valid; *p && count < 256; p = g_utf8_next_char(p), ++count) {
      if (g_unichar_iscntrl(g_utf8_get_char(p)))
        result += ' ';
      else
        result.append(p, static_cast<std::size_t>(g_utf8_next_char(p) - p));
    }
    while (!result.empty() && result.back() == ' ')
      result.pop_back();
    if (!result.empty())
      values.insert_or_assign(role, std::move(result));
  }

  Source inspect(const Request& request, GCancellable* cancel) {
    if (request.scope == Scope::Never)
      return {};
    g_autoptr(GFile) file = g_file_new_for_commandline_arg(request.location.c_str());
    g_autofree char* path = g_file_get_path(file);
    auto lookupMount = [](const char* filename) {
      if (!filename)
        return static_cast<GUnixMountEntry*>(nullptr);
#if GLIB_CHECK_VERSION(2, 84, 0)
      return g_unix_mount_entry_for(filename, nullptr);
#else
      return g_unix_mount_for(filename, nullptr);
#endif
    };
#if GLIB_CHECK_VERSION(2, 84, 0)
    const auto freeMount = g_unix_mount_entry_free;
    const auto mountType = g_unix_mount_entry_get_fs_type;
    const auto mountSource = g_unix_mount_entry_get_device_path;
#else
    const auto freeMount = g_unix_mount_free;
    const auto mountType = g_unix_mount_get_fs_type;
    const auto mountSource = g_unix_mount_get_device_path;
#endif
    const std::unique_ptr<GUnixMountEntry, decltype(freeMount)> mount(lookupMount(path), freeMount);
    if (request.scope == Scope::Local) {
      if (!path && !g_file_has_uri_scheme(file, "trash"))
        return {};
      if (mount) {
        const std::string_view type = mountType(mount.get());
        const bool remote = type.starts_with("nfs")
            || type.starts_with("fuse.")
            || type == "fuse"
            || type == "cifs"
            || type == "smb3"
            || type == "smbfs"
            || type == "9p"
            || type == "ceph";
        if (remote)
          return {};
      }
      if (path) {
        g_autoptr(GFileInfo) fs = g_file_query_filesystem_info(file, "filesystem::remote", cancel, nullptr);
        if (fs && g_file_info_get_attribute_boolean(fs, "filesystem::remote"))
          return {};
      }
    }
    g_autoptr(GFileInfo) info =
        g_file_query_info(file, revisionAttributes, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, nullptr);
    if (!info)
      return {};
    const auto string = [&](const char* name) {
      const char* value = g_file_info_get_attribute_string(info, name);
      return std::string_view(value ? value : "");
    };
    const auto number = [&](const char* name) { return g_file_info_get_attribute_uint64(info, name); };
    const auto nanos = [&](const char* ns, const char* us) {
      return g_file_info_has_attribute(info, ns) ? g_file_info_get_attribute_uint32(info, ns)
                                                 : g_file_info_get_attribute_uint32(info, us) * 1000U;
    };
    const auto device = g_file_info_get_attribute_uint32(info, "unix::device");
    const auto id = string("id::file");
    const auto fs = string("id::filesystem");
    const auto etag = string("etag::value");
    const bool identity = (device && g_file_info_has_attribute(info, "unix::inode")) || (!id.empty() && !fs.empty());
    const bool revision = !etag.empty()
        || (g_file_info_has_attribute(info, "time::modified") && g_file_info_has_attribute(info, "time::changed"));
    auto drive = path && device ? driveFor(device) : std::string{};
    if (drive.empty() && mount) {
      struct stat block{};
      const char* source = mountSource(mount.get());
      if (source
          && std::string_view(source).starts_with("/dev/")
          && stat(source, &block) == 0
          && S_ISBLK(block.st_mode))
        drive = driveFor(block.st_rdev);
    }
    return {
        .revision = identity && revision
            ? std::format(
                  "{}:{}:{}:{}:{}:{}:{}:{}:{}:{}", device, number("unix::inode"), id, fs, etag,
                  number("standard::size"), number("time::modified"),
                  nanos("time::modified-nsec", "time::modified-usec"), number("time::changed"),
                  nanos("time::changed-nsec", "time::changed-usec")
              )
            : std::string{},
        .drive = std::move(drive),
        .allowed = true,
    };
  }

  bool supportsExtendedMetadata(const std::filesystem::path& path, const std::string& mime) {
    const auto type = metadataMime(path, mime);
    return imageMetadataType(type)
        || audiovisualMetadataType(type)
        || documentMetadataType(type) != DocumentMetadataType::Unsupported;
  }

  Values extract(const Request& request, GCancellable* cancel) {
    Values out;
    g_autoptr(GFile) file = g_file_new_for_commandline_arg(request.location.c_str());
    g_autoptr(GFileInfo) info =
        g_file_query_info(file, attributes, G_FILE_QUERY_INFO_NOFOLLOW_SYMLINKS, cancel, nullptr);
    if (!info)
      return out;
    g_autofree char* path = g_file_get_path(file);
    const char* content = g_file_info_get_content_type(info);
    const std::string mime =
        metadataMime(request.location, content && !g_content_type_is_unknown(content) ? content : request.mime);
    const auto attribute = [&](Role role, const char* key) {
      g_autofree char* value = g_file_info_get_attribute_as_string(info, key);
      if (value)
        putText(out, role, value);
    };
    const auto putPath = [&](Role role, const char* value) {
      if (value && *value) {
        g_autofree char* valid = g_utf8_make_valid(value, -1);
        out.emplace(role, std::string(valid));
      }
    };
    bool contentRoles = false;
    for (const auto role : request.roles) {
      switch (role) {
      case Role::MimeType:
        putText(out, role, mime);
        break;
      case Role::Deleted: {
        g_autoptr(GDateTime) deleted = g_file_info_get_deletion_date(info);
        if (deleted)
          out.emplace(role, g_date_time_to_unix(deleted));
        break;
      }
      case Role::Link:
        putPath(role, g_file_info_get_symlink_target(info));
        break;
      case Role::Origin:
        if (const auto* origin = g_file_info_get_attribute_byte_string(info, "trash::orig-path"))
          putPath(role, origin);
        else if (const auto* download = g_file_info_get_attribute_string(info, "metadata::download-uri"))
          putPath(role, download);
        else
          putPath(role, g_file_info_get_attribute_string(info, "xattr::xdg.origin.url"));
        break;
      case Role::Permissions:
        if (g_file_info_has_attribute(info, "unix::mode"))
          out.emplace(role, static_cast<std::int64_t>(g_file_info_get_attribute_uint32(info, "unix::mode") & 07777));
        break;
      case Role::Owner:
        attribute(role, "owner::user");
        break;
      case Role::Group:
        attribute(role, "owner::group");
        break;
      case Role::Path:
      case Role::Folder:
      case Role::Extension:
        break; // The caller owns presentation paths.
      default:
        contentRoles = true;
        break;
      }
    }
    if (!contentRoles || g_file_info_get_file_type(info) != G_FILE_TYPE_REGULAR || g_cancellable_is_cancelled(cancel))
      return out;

    // Pin regular files so a replacement or symlink cannot redirect a decoder.
    if (!path && request.scope != Scope::All)
      return out;
    FileDescriptor input{path ? open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW) : stageRemote(file, cancel)};
    struct stat status{};
    if (input.value < 0 || fstat(input.value, &status) < 0 || !S_ISREG(status.st_mode))
      return out;
    const auto source = std::format("/proc/self/fd/{}", input.value);
    extractDocument(source, mime, request.roles, cancel, out);
    extractMedia(source, mime, request.roles, cancel, out);
    std::erase_if(out, [&](const auto& item) { return !std::ranges::contains(request.roles, item.first); });
    return out;
  }
} // namespace nythera::metadata
