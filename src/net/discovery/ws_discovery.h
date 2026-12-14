// Adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
#pragma once

#include "net/discovery/types.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <vector>

namespace net::discovery {

  struct WsDiscoveryOptions {
    std::chrono::milliseconds listenWindow{2500};
    bool fetchMetadata = true;
  };

  struct WsDiscoveryResult {
    std::vector<DiscoveryObservation> observations;
    std::vector<std::string> warnings;
  };

  [[nodiscard]] WsDiscoveryResult runWsDiscovery(
      const std::atomic<bool>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation = {},
      WsDiscoveryOptions options = {}
  );

} // namespace net::discovery
