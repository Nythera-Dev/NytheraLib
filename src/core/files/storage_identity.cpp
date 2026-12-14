#include "core/files/storage_identity.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <gio/gio.h>
#include <gio/gunixmounts.h>
#include <memory>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unordered_set>

namespace nythera::files {
  namespace {

    bool pathStartsWith(const std::filesystem::path& path, const std::filesystem::path& prefix) {
      auto p = prefix.begin();
      auto c = path.begin();
      for (; p != prefix.end(); ++p, ++c) {
        if (c == path.end() || *p != *c)
          return false;
      }
      return true;
    }

    std::string mountFsType(GUnixMountEntry* mount) {
#if GLIB_CHECK_VERSION(2, 84, 0)
      const char* value = g_unix_mount_entry_get_fs_type(mount);
#else
      const char* value = g_unix_mount_get_fs_type(mount);
#endif
      return value ? std::string(value) : std::string{};
    }

    std::string mountDevicePath(GUnixMountEntry* mount) {
#if GLIB_CHECK_VERSION(2, 84, 0)
      const char* value = g_unix_mount_entry_get_device_path(mount);
#else
      const char* value = g_unix_mount_get_device_path(mount);
#endif
      return value ? std::string(value) : std::string{};
    }

    struct MountEntryDeleter {
      void operator()(GUnixMountEntry* mount) const noexcept {
        if (!mount)
          return;
#if GLIB_CHECK_VERSION(2, 84, 0)
        g_unix_mount_entry_free(mount);
#else
        g_unix_mount_free(mount);
#endif
      }
    };

    std::unique_ptr<GUnixMountEntry, MountEntryDeleter> lookupMountForPath(const char* filename) {
      if (!filename)
        return {};
#if GLIB_CHECK_VERSION(2, 84, 0)
      return std::unique_ptr<GUnixMountEntry, MountEntryDeleter>(
          g_unix_mount_entry_for(filename, nullptr)
      );
#else
      return std::unique_ptr<GUnixMountEntry, MountEntryDeleter>(
          g_unix_mount_for(filename, nullptr)
      );
#endif
    }

  } // namespace

  bool isRemoteFilesystemType(std::string_view fsType) noexcept {
    return fsType.starts_with("nfs")
        || fsType.starts_with("fuse.")
        || fsType == "fuse"
        || fsType == "cifs"
        || fsType == "smb3"
        || fsType == "smbfs"
        || fsType == "9p"
        || fsType == "ceph";
  }

  StorageKey identifyStorageForDevice(dev_t device, const std::filesystem::path& sysfsRoot) {
    if (device == 0)
      return {};
    std::error_code error;
    auto sys = std::filesystem::canonical(
        sysfsRoot / "dev" / "block" / std::format("{}:{}", major(device), minor(device)),
        error
    );
    if (error)
      return {};
    if (std::filesystem::exists(sys / "partition", error))
      sys = sys.parent_path();

    // Resolve a single physical slave for stacked block devices, bounded to prevent cycles.
    for (int depth = 0; depth < 16; ++depth) {
      std::filesystem::directory_iterator slave(sys / "slaves", error);
      if (error || slave == std::filesystem::directory_iterator{})
        break;
      const auto child = slave->path();
      slave.increment(error);
      if (error || slave != std::filesystem::directory_iterator{})
        return {};
      sys = std::filesystem::canonical(child, error);
      if (error)
        return {};
      if (std::filesystem::exists(sys / "partition", error))
        sys = sys.parent_path();
    }

    const auto virtualRoot = std::filesystem::canonical(sysfsRoot / "devices" / "virtual", error);
    if (!error && pathStartsWith(sys, virtualRoot))
      return {};

    int rotational = 0;
    std::ifstream rotationalFile(sys / "queue" / "rotational");
    if (!(rotationalFile >> rotational) || rotational != 1)
      return {};
    return StorageKey{.hddId = sys.string()};
  }

  StorageKey
  identifyStorageForPath(const std::string& location, const std::filesystem::path& sysfsRoot) {
    if (location.empty())
      return {};

    std::string localPath = location;
    if (location.contains("://")) {
      if (!location.starts_with("file://"))
        return {};
      g_autoptr(GFile) file = g_file_new_for_uri(location.c_str());
      g_autofree char* decoded = file ? g_file_get_path(file) : nullptr;
      if (!decoded)
        return {};
      localPath = decoded;
    }

    std::filesystem::path probe(localPath);
    struct stat st{};
    bool found = false;
    for (;;) {
      if (stat(probe.c_str(), &st) == 0 || lstat(probe.c_str(), &st) == 0) {
        found = true;
        break;
      }
      const auto parent = probe.parent_path();
      if (parent.empty() || parent == probe)
        break;
      probe = parent;
    }
    if (!found)
      return {};

    const auto mount = lookupMountForPath(probe.c_str());
    if (mount && isRemoteFilesystemType(mountFsType(mount.get())))
      return {};

    if (auto key = identifyStorageForDevice(st.st_dev, sysfsRoot); key.isPhysicalHdd())
      return key;

    if (mount) {
      const auto devicePath = mountDevicePath(mount.get());
      struct stat block{};
      if (devicePath.starts_with("/dev/")
          && stat(devicePath.c_str(), &block) == 0
          && S_ISBLK(block.st_mode))
        return identifyStorageForDevice(block.st_rdev, sysfsRoot);
    }

    return {};
  }

  std::vector<std::string> identifyContentionDrives(
      std::span<const std::string> locations,
      const std::filesystem::path& sysfsRoot
  ) {
    std::vector<std::string> drives;
    std::unordered_set<std::string> seenLocations;
    seenLocations.reserve(locations.size());
    for (const auto& location : locations) {
      if (location.empty() || !seenLocations.insert(location).second)
        continue;
      auto key = identifyStorageForPath(location, sysfsRoot);
      if (key.isPhysicalHdd())
        drives.push_back(std::move(key.hddId));
    }
    std::ranges::sort(drives);
    drives.erase(std::ranges::unique(drives).begin(), drives.end());
    return drives;
  }

} // namespace nythera::files
