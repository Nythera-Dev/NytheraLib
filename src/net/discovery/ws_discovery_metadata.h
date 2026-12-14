// Adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
#pragma once

#include "net/discovery/ws_discovery_protocol.h"

#include <atomic>
#include <string>

namespace net::discovery::wsd {

  // Worker-only HTTP lookup. The caller supplies a validated, sender-pinned metadataTarget.
  [[nodiscard]] std::string fetchMetadataName(
      const MetadataTarget& target,
      const std::string& endpoint,
      bool modern,
      const std::atomic<bool>& cancel
  );

} // namespace net::discovery::wsd
