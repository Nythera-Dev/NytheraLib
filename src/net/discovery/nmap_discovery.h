#pragma once

#include "net/discovery/types.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace net::discovery {

  struct NmapScanTarget {
    std::string adapterName;
    std::string cidr;
    bool operator==(const NmapScanTarget&) const = default;
  };

  struct NmapDiscoveryResult {
    bool available = false;
    std::vector<DiscoveryObservation> observations;
    std::vector<std::string> warnings;
  };

  [[nodiscard]] bool isNmapAvailable();

  // Collects deduplicated IPv4 scan targets for active running non-loopback adapters,
  // clamping subnets larger than /22 to the /22 containing the host IP.
  [[nodiscard]] std::vector<NmapScanTarget>
  collectNmapScanTargets(const std::vector<AdapterInfo>& adapters);

  // Parses `nmap -sn -oX -` XML output into DiscoveryObservation records.
  // Retains all up hosts regardless of services/ports.
  [[nodiscard]] std::vector<DiscoveryObservation>
  parseNmapHostDiscoveryXml(std::string_view xml, std::string_view adapterName = {});

  // Runs unprivileged `nmap -sn -oX - <cidr>` general host discovery only (no port scanning).
  [[nodiscard]] NmapDiscoveryResult runNmapHostDiscovery(
      const std::vector<AdapterInfo>& adapters,
      const std::shared_ptr<std::atomic<bool>>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation = {},
      std::chrono::milliseconds timeoutPerTarget = std::chrono::seconds(20)
  );

} // namespace net::discovery
