#pragma once

#include "net/discovery/avahi_discovery.h"
#include "net/discovery/network_discovery_merger.h"
#include "net/discovery/nmap_discovery.h"
#include "net/discovery/types.h"
#include "net/discovery/ws_discovery.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace net::discovery {

  // Runs available LAN discovery mechanisms concurrently and progressively merges results.
  class NetworkDiscoveryService {
  public:
    struct Providers {
      std::function<NetworkSystemSnapshot()> readSystem;
      std::function<WsDiscoveryResult(
          const std::atomic<bool>& cancel,
          const std::function<void(DiscoveryObservation)>& onObservation
      )>
          runWsDiscovery;
      std::function<NmapDiscoveryResult(
          const std::vector<AdapterInfo>& adapters,
          const std::shared_ptr<std::atomic<bool>>& cancel,
          const std::function<void(DiscoveryObservation)>& onObservation
      )>
          runNmap;
      std::function<AvahiDiscoveryResult(
          const std::shared_ptr<std::atomic<bool>>& cancel,
          const std::function<void(DiscoveryObservation)>& onObservation
      )>
          runAvahi;
      std::function<bool()> isNmapAvailable;
      std::function<bool()> isAvahiAvailable;
    };

    using SnapshotCallback = std::function<void(NetworkDiscoverySnapshot)>;

    [[nodiscard]] static Providers defaultProviders();

    explicit NetworkDiscoveryService(Providers providers = defaultProviders());
    ~NetworkDiscoveryService();

    NetworkDiscoveryService(const NetworkDiscoveryService&) = delete;
    NetworkDiscoveryService& operator=(const NetworkDiscoveryService&) = delete;

    // Starts an asynchronous refresh if idle; returns false and reuses the active scan if already
    // scanning.
    bool startRefresh();
    void cancel();
    void waitForIdle();

    [[nodiscard]] bool isScanning() const noexcept;
    [[nodiscard]] NetworkDiscoverySnapshot snapshot() const;

    std::size_t subscribe(SnapshotCallback callback);
    void unsubscribe(std::size_t id);

  private:
    void runScan(std::shared_ptr<std::atomic<bool>> cancelToken);
    void notifySubscribers(const NetworkDiscoverySnapshot& snap) const;

    Providers m_providers;

    mutable std::mutex m_mutex;
    NetworkDiscoveryMerger m_merger;
    NetworkDiscoverySnapshot m_snapshot;
    std::vector<std::string> m_warnings;
    bool m_scanning = false;
    bool m_nmapAvailable = false;
    bool m_avahiAvailable = false;

    mutable std::mutex m_subMutex;
    std::unordered_map<std::size_t, SnapshotCallback> m_subscribers;
    std::size_t m_nextSubscriberId = 1;

    std::mutex m_threadMutex;
    std::shared_ptr<std::atomic<bool>> m_cancelToken;
    std::thread m_coordinatorThread;
  };

} // namespace net::discovery
