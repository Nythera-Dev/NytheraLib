#pragma once

#include "net/discovery/types.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace net::discovery {

  // Normalises a 6-octet MAC address to lowercase `aa:bb:cc:dd:ee:ff`.
  // Rejects malformed strings, all-zero `00:00:00:00:00:00`, and broadcast `ff:ff:ff:ff:ff:ff`.
  [[nodiscard]] std::string normalizeMacAddress(std::string_view mac);

  // Strips an optional `%zone`, parses as IPv4 or IPv6, and formats canonically.
  // Returns an empty string if invalid.
  [[nodiscard]] std::string normalizeIpAddress(std::string_view ip, bool* isIpv6 = nullptr);

  // Trims whitespace, lowercases ASCII, and strips trailing `.` and `.local`.
  // Rejects empty strings, `localhost`, and bare IP literals.
  [[nodiscard]] std::string normalizeHostname(std::string_view hostname);

  // Classifies an adapter without excluding virtual interfaces.
  [[nodiscard]] AdapterKind classifyAdapterKind(
      std::string_view ifName,
      std::string_view linkInfoKind,
      bool isLoopback,
      bool isWireless,
      bool isSysfsVirtual
  );

  // Computes the Nmap IPv4 scan CIDR for a local subnet.
  // Scans up to /22 normally; restricts larger subnets (< /22) to the /22 containing `ipv4Address`.
  [[nodiscard]] std::optional<std::string>
  computeNmapScanCidr(std::string_view ipv4Address, std::uint8_t prefixLength);

  // Pure Netlink binary buffer parsers (also used by offline unit tests).
  void parseNetlinkLinks(std::span<const std::byte> buffer, std::vector<AdapterInfo>& out);
  void parseNetlinkAddresses(
      std::span<const std::byte> buffer,
      std::unordered_map<std::uint32_t, std::vector<SubnetPrefix>>& out
  );
  void parseNetlinkRoutes(std::span<const std::byte> buffer, std::vector<RouteEntry>& out);
  void parseNetlinkNeighbours(std::span<const std::byte> buffer, std::vector<NeighbourEntry>& out);

  // Reads active interfaces, routes, and neighbour entries from Linux NETLINK_ROUTE.
  [[nodiscard]] NetworkSystemSnapshot readNetworkSystemSnapshot();

  // Converts routing and neighbour records into discovery observations.
  [[nodiscard]] std::vector<DiscoveryObservation>
  observationsFromSystemSnapshot(const NetworkSystemSnapshot& system);

} // namespace net::discovery
