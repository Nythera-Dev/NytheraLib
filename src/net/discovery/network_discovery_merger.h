#pragma once

#include "net/discovery/types.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace net::discovery {

  // Pure progressive merger and conservative classifier for LAN discovery observations.
  class NetworkDiscoveryMerger {
  public:
    void reset(std::vector<AdapterInfo> adapters = {});
    void setAdapters(std::vector<AdapterInfo> adapters);

    void addObservation(const DiscoveryObservation& observation);
    void addObservations(std::span<const DiscoveryObservation> observations);

    [[nodiscard]] NetworkDiscoverySnapshot buildSnapshot(
        bool scanning = false,
        bool nmapAvailable = false,
        bool avahiAvailable = false,
        std::vector<std::string> warnings = {}
    ) const;

    [[nodiscard]] std::size_t deviceCount() const noexcept { return m_devices.size(); }

  private:
    struct DeviceRecord {
      std::string explicitDisplayName;
      std::vector<std::string> hostnames;
      std::vector<std::string> ipv4Addresses;
      std::vector<std::string> ipv6Addresses;
      std::vector<std::string> macAddresses;
      std::vector<std::string> adapters;
      std::vector<std::uint16_t> openPorts;
      std::vector<std::string> avahiServices;
      std::vector<std::string> metadataNotes;
      std::vector<FilesystemDestination> destinations;
      bool isGateway = false;
      InfrastructureHint infrastructureHint = InfrastructureHint::None;
      std::optional<std::string> explicitManagementUrl;
      std::uint32_t sourcesMask = 0;
    };

    static void mergeRecordInto(DeviceRecord& target, DeviceRecord&& source);
    static void applyPassiveToRecord(DeviceRecord& target, const DeviceRecord& passive);
    static bool recordsShareIdentity(const DeviceRecord& a, const DeviceRecord& b);
    static bool passiveMatchesActive(const DeviceRecord& active, const DeviceRecord& passive);
    static DeviceRecord normalizeObservation(const DiscoveryObservation& observation);
    static DeviceKind classifyDevice(const DeviceRecord& record);
    static std::optional<std::string>
    resolveManagementUrl(const DeviceRecord& record, DeviceKind kind);
    static std::string computeStableId(const DeviceRecord& record);
    static std::string computeDisplayName(const DeviceRecord& record);

    std::vector<AdapterInfo> m_adapters;
    std::vector<DeviceRecord> m_devices;
    std::vector<DeviceRecord> m_passiveEnrichments;
    std::uint64_t m_generation = 0;
  };

} // namespace net::discovery
