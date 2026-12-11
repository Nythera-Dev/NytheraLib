#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace net::discovery {

  enum class DiscoverySource : std::uint32_t {
    None = 0,
    Neighbour = 1U << 0,
    Routing = 1U << 1,
    WsDiscovery = 1U << 2,
    Avahi = 1U << 3,
    Nmap = 1U << 4,
    Mounted = 1U << 5,
  };

  [[nodiscard]] constexpr std::uint32_t operator|(DiscoverySource a, DiscoverySource b) noexcept {
    return static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b);
  }

  [[nodiscard]] constexpr std::uint32_t operator|(std::uint32_t a, DiscoverySource b) noexcept {
    return a | static_cast<std::uint32_t>(b);
  }

  [[nodiscard]] constexpr bool hasSource(std::uint32_t mask, DiscoverySource source) noexcept {
    return (mask & static_cast<std::uint32_t>(source)) != 0U;
  }

  enum class AdapterKind : std::uint8_t {
    Unknown,
    Ethernet,
    Wireless,
    Virtual,
    Bridge,
    Vlan,
    Loopback,
  };

  struct SubnetPrefix {
    std::string address;
    std::uint8_t prefixLength = 0;
    bool ipv6 = false;
    bool operator==(const SubnetPrefix&) const = default;
  };

  struct AdapterInfo {
    std::uint32_t ifIndex = 0;
    std::string name;
    std::string displayLabel;
    std::string macAddress;
    AdapterKind kind = AdapterKind::Unknown;
    bool isUp = false;
    bool isRunning = false;
    bool isLoopback = false;
    bool isVirtual = false;
    std::vector<SubnetPrefix> subnets;
    std::vector<std::string> gatewayAddresses;
  };

  enum class NeighbourState : std::uint8_t {
    Unknown,
    Incomplete,
    Reachable,
    Stale,
    Delay,
    Probe,
    Failed,
    Permanent,
  };

  struct NeighbourEntry {
    std::uint32_t ifIndex = 0;
    std::string adapterName;
    std::string ipAddress;
    bool ipv6 = false;
    std::string macAddress;
    NeighbourState state = NeighbourState::Unknown;
    bool isRouter = false;
  };

  struct RouteEntry {
    std::uint32_t ifIndex = 0;
    std::string adapterName;
    std::string destination;
    std::uint8_t prefixLength = 0;
    std::string gateway;
    bool ipv6 = false;
    bool isDefault = false;
    std::uint32_t metric = 0;
  };

  struct NetworkSystemSnapshot {
    std::vector<AdapterInfo> adapters;
    std::vector<RouteEntry> routes;
    std::vector<NeighbourEntry> neighbours;
    std::vector<std::string> warnings;
  };

  enum class FilesystemProtocol : std::uint8_t {
    Smb,
    Nfs,
    MountedLocal,
  };

  struct FilesystemDestination {
    FilesystemProtocol protocol = FilesystemProtocol::Smb;
    std::string label;
    std::string uri;
    std::string mountedPath;
    bool operator==(const FilesystemDestination&) const = default;
  };

  enum class DeviceKind : std::uint8_t {
    Unknown,
    Router,
    Switch,
    Modem,
    FileServer,
    Workstation,
    MediaDevice,
    Printer,
  };

  enum class InfrastructureHint : std::uint8_t {
    None,
    Router,
    Switch,
    Modem,
  };

  struct DiscoveryObservation {
    DiscoverySource source = DiscoverySource::None;
    std::string displayName;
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
    bool activeReachability = true;
    InfrastructureHint infrastructureHint = InfrastructureHint::None;
    std::optional<std::string> explicitManagementUrl;
  };

  struct DiscoveredDevice {
    std::string id;
    std::string displayName;
    std::vector<std::string> hostnames;
    std::vector<std::string> ipv4Addresses;
    std::vector<std::string> ipv6Addresses;
    std::vector<std::string> macAddresses;
    std::vector<std::string> adapters;
    std::vector<std::uint16_t> openPorts;
    std::vector<std::string> avahiServices;
    std::vector<std::string> metadataNotes;
    std::vector<FilesystemDestination> destinations;
    DeviceKind kind = DeviceKind::Unknown;
    bool isGateway = false;
    std::optional<std::string> managementUrl;
    std::uint32_t sourcesMask = 0;
  };

  struct NetworkDiscoverySnapshot {
    std::vector<AdapterInfo> adapters;
    std::vector<DiscoveredDevice> devices;
    bool scanning = false;
    bool nmapAvailable = false;
    bool avahiAvailable = false;
    std::vector<std::string> warnings;
    std::uint64_t generation = 0;
  };

} // namespace net::discovery
