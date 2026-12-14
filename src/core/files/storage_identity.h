#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <vector>

namespace nythera::files {

  struct StorageKey {
    std::string hddId;

    [[nodiscard]] bool isPhysicalHdd() const noexcept { return !hddId.empty(); }
    bool operator==(const StorageKey&) const = default;
  };

  [[nodiscard]] bool isRemoteFilesystemType(std::string_view fsType) noexcept;

  [[nodiscard]] StorageKey
  identifyStorageForDevice(dev_t device, const std::filesystem::path& sysfsRoot = "/sys");

  [[nodiscard]] StorageKey identifyStorageForPath(
      const std::string& location,
      const std::filesystem::path& sysfsRoot = "/sys"
  );

  [[nodiscard]] std::vector<std::string> identifyContentionDrives(
      std::span<const std::string> locations,
      const std::filesystem::path& sysfsRoot = "/sys"
  );

} // namespace nythera::files
