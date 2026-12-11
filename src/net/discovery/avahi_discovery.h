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

  struct AvahiDiscoveryResult {
    bool available = false;
    std::vector<DiscoveryObservation> observations;
    std::vector<std::string> warnings;
  };

  [[nodiscard]] bool isAvahiBrowseAvailable();

  // Decodes Avahi parsable decimal escapes (`\032` -> space, etc.).
  [[nodiscard]] std::string unescapeAvahiText(std::string_view text);

  // Parses `avahi-browse --all --resolve --parsable --terminate --no-db-lookup` output.
  // Preserves advertised non-standard SMB/NFS ports in URIs.
  [[nodiscard]] std::vector<DiscoveryObservation> parseAvahiBrowseOutput(std::string_view output);

  // Runs optional `avahi-browse` discovery.
  [[nodiscard]] AvahiDiscoveryResult runAvahiDiscovery(
      const std::shared_ptr<std::atomic<bool>>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation = {},
      std::chrono::milliseconds timeout = std::chrono::seconds(8)
  );

} // namespace net::discovery
