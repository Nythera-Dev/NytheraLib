#include "net/discovery/network_discovery_service.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace {

  struct ProviderGate {
    std::mutex mutex;
    std::condition_variable changed;
    bool released = false;
    int arrived = 0;

    void arrive() {
      std::unique_lock lock(mutex);
      ++arrived;
      changed.notify_all();
    }

    void arriveAndWait() {
      arrive();
      std::unique_lock lock(mutex);
      if (!changed.wait_for(lock, std::chrono::seconds(5), [&] { return released; })) {
        std::cerr << "Timed out waiting for provider release\n";
        std::abort();
      }
    }

    bool waitForArrivals(int count) {
      std::unique_lock lock(mutex);
      return changed.wait_for(lock, std::chrono::seconds(2), [&] { return arrived >= count; });
    }

    void release() {
      std::scoped_lock lock(mutex);
      released = true;
      changed.notify_all();
    }
  };

  bool check(bool cond, const char* msg) {
    if (!cond)
      std::cerr << "FAIL: " << msg << '\n';
    return cond;
  }

} // namespace

int main() {
  using namespace net::discovery;
  bool ok = true;

  // 1. Concurrent progressive merging + scan coalescing + warning aggregation
  {
    ProviderGate gate;
    NetworkDiscoveryService::Providers providers{
        .readSystem =
            [] {
              NetworkSystemSnapshot sys;
              sys.adapters.push_back(
                  AdapterInfo{
                      .ifIndex = 2,
                      .name = "eno1",
                      .displayLabel = "Ethernet (eno1)",
                      .kind = AdapterKind::Ethernet,
                      .isUp = true,
                      .isRunning = true,
                  }
              );
              sys.routes.push_back(
                  RouteEntry{
                      .ifIndex = 2,
                      .adapterName = "eno1",
                      .gateway = "192.168.50.1",
                      .isDefault = true,
                  }
              );
              return sys;
            },
        .runWsDiscovery =
            [&gate](
                const std::atomic<bool>&,
                const std::function<void(DiscoveryObservation)>& onObs
            ) {
              gate.arriveAndWait();
              WsDiscoveryResult res;
              DiscoveryObservation obs;
              obs.source = DiscoverySource::WsDiscovery;
              obs.displayName = "WIN-PC";
              obs.hostnames = {"win-pc"};
              obs.ipv4Addresses = {"192.168.50.15"};
              obs.adapters = {"eno1"};
              obs.destinations.push_back(
                  {FilesystemProtocol::Smb, "WIN-PC", "smb://192.168.50.15/", ""}
              );
              onObs(obs);
              res.observations.push_back(obs);
              return res;
            },
        .runNmap =
            [&gate](
                const std::vector<AdapterInfo>&,
                const std::shared_ptr<std::atomic<bool>>&,
                const std::function<void(DiscoveryObservation)>& onObs
            ) {
              gate.arriveAndWait();
              NmapDiscoveryResult res;
              res.available = true;
              DiscoveryObservation obs;
              obs.source = DiscoverySource::Nmap;
              obs.ipv4Addresses = {"192.168.50.15"};
              obs.macAddresses = {"00:11:22:33:44:15"};
              obs.adapters = {"eno1"};
              onObs(obs);
              res.observations.push_back(obs);
              return res;
            },
        .runAvahi =
            [&gate](
                const std::shared_ptr<std::atomic<bool>>&,
                const std::function<void(DiscoveryObservation)>& onObs
            ) {
              gate.arriveAndWait();
              AvahiDiscoveryResult res;
              res.available = true;
              res.warnings.emplace_back("avahi partial note");
              DiscoveryObservation obs;
              obs.source = DiscoverySource::Avahi;
              obs.displayName = "MediaBox";
              obs.ipv4Addresses = {"192.168.50.31"};
              obs.adapters = {"eno1"};
              obs.avahiServices = {"_googlecast._tcp"};
              onObs(obs);
              res.observations.push_back(obs);
              return res;
            },
        .isNmapAvailable = [] { return true; },
        .isAvahiAvailable = [] { return true; },
    };

    NetworkDiscoveryService service(std::move(providers));
    std::atomic<int> snapshotUpdates{0};
    service.subscribe([&](const NetworkDiscoverySnapshot&) { ++snapshotUpdates; });

    ok &= check(service.startRefresh(), "first startRefresh succeeds");
    ok &= check(gate.waitForArrivals(3), "all providers reached the test barrier");
    ok &= check(!service.startRefresh(), "overlapping startRefresh coalesces and returns false");

    gate.release();
    service.waitForIdle();

    const auto snap = service.snapshot();
    ok &= check(!snap.scanning, "final snapshot scanning=false");
    ok &= check(snap.nmapAvailable && snap.avahiAvailable, "availability flags set");
    ok &= check(snapshotUpdates.load() >= 3, "progressive snapshot updates emitted");
    ok &= check(snap.devices.size() == 3, "gateway + merged WIN-PC + MediaBox = 3 devices");
    ok &= check(
        snap.warnings == std::vector<std::string>{"avahi partial note"},
        "warnings aggregated"
    );

    bool foundMergedWin = false;
    for (const auto& d : snap.devices) {
      if (d.ipv4Addresses == std::vector<std::string>{"192.168.50.15"}) {
        foundMergedWin = hasSource(d.sourcesMask, DiscoverySource::WsDiscovery)
            && hasSource(d.sourcesMask, DiscoverySource::Nmap)
            && d.macAddresses == std::vector<std::string>{"00:11:22:33:44:15"};
      }
    }
    ok &= check(foundMergedWin, "WS-Discovery and Nmap observations merged");
  }

  // 2. Clean cancellation on destruction while providers are running
  {
    ProviderGate gate;
    std::atomic<int> cancelled{0};
    const auto waitForCancellation = [&](const std::atomic<bool>& cancel) {
      gate.arrive();
      // Providers receive an atomic flag without a wakeup notification.
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
      while (!cancel.load() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      if (cancel.load())
        ++cancelled;
    };
    NetworkDiscoveryService::Providers slowProviders{
        .readSystem = [] { return NetworkSystemSnapshot{}; },
        .runWsDiscovery =
            [&waitForCancellation](
                const std::atomic<bool>& cancel,
                const std::function<void(DiscoveryObservation)>&
            ) {
              waitForCancellation(cancel);
              return WsDiscoveryResult{};
            },
        .runNmap =
            [&waitForCancellation](
                const std::vector<AdapterInfo>&,
                const std::shared_ptr<std::atomic<bool>>& cancel,
                const std::function<void(DiscoveryObservation)>&
            ) {
              waitForCancellation(*cancel);
              return NmapDiscoveryResult{};
            },
        .runAvahi =
            [&waitForCancellation](
                const std::shared_ptr<std::atomic<bool>>& cancel,
                const std::function<void(DiscoveryObservation)>&
            ) {
              waitForCancellation(*cancel);
              return AvahiDiscoveryResult{};
            },
        .isNmapAvailable = [] { return false; },
        .isAvahiAvailable = [] { return false; },
    };

    {
      NetworkDiscoveryService service(std::move(slowProviders));
      ok &= check(service.startRefresh(), "slow scan started");
      ok &= check(gate.waitForArrivals(3), "providers are running before destruction");
    }
    ok &= check(cancelled == 3, "destruction cancels and joins all providers");
  }

  // Cancellation drops late observations; a subsequent refresh starts cleanly, emits its
  // own results, honors unsubscribe between updates, and recovers from provider warnings.
  {
    ProviderGate gate;
    ProviderGate betweenUpdates;
    std::atomic<int> calls{0};
    NetworkDiscoveryService::Providers providers{
        .readSystem = [] { return NetworkSystemSnapshot{}; },
        .runWsDiscovery =
            [&gate, &betweenUpdates, &calls](
                const std::atomic<bool>&,
                const std::function<void(DiscoveryObservation)>& onObservation
            ) {
              const int call = ++calls;
              WsDiscoveryResult result;
              if (call == 1) {
                gate.arriveAndWait();
                DiscoveryObservation late;
                late.source = DiscoverySource::WsDiscovery;
                late.displayName = "cancelled-result";
                late.ipv4Addresses = {"192.0.2.10"};
                onObservation(late);
                result.observations.push_back(late);
              } else if (call <= 3) {
                DiscoveryObservation first;
                first.source = DiscoverySource::WsDiscovery;
                first.displayName = call == 2 ? "partial-result" : "recovered-result";
                first.ipv4Addresses = {call == 2 ? "192.0.2.20" : "192.0.2.30"};
                onObservation(first);
                result.observations.push_back(first);
                if (call == 2) {
                  result.warnings.emplace_back("provider partial failure");
                  betweenUpdates.arriveAndWait();
                }
              }
              return result;
            },
        .runNmap = [](const auto&, const auto&, const auto&) { return NmapDiscoveryResult{}; },
        .runAvahi = [](const auto&, const auto&) { return AvahiDiscoveryResult{}; },
        .isNmapAvailable = [] { return false; },
        .isAvahiAvailable = [] { return false; },
    };

    NetworkDiscoveryService service(std::move(providers));
    std::atomic<int> updates{0};
    std::atomic<bool> progressive{false};
    const auto subscription = service.subscribe([&](const NetworkDiscoverySnapshot& snapshot) {
      ++updates;
      if (snapshot.scanning && !snapshot.devices.empty())
        progressive = true;
    });
    ok &= check(service.startRefresh(), "cancellable refresh starts");
    ok &= check(gate.waitForArrivals(1), "provider reached cancellation barrier");
    service.cancel();
    gate.release();
    service.waitForIdle();
    ok &= check(!service.isScanning(), "cancelled refresh reaches completion state");
    ok &= check(
        service.snapshot().devices.empty(),
        "late provider observation is ignored after cancel"
    );

    ok &= check(!progressive, "cancelled devices were never published to subscribers");
    ok &= check(service.startRefresh(), "refresh can restart after cancellation");
    ok &= check(betweenUpdates.waitForArrivals(1), "second provider paused between updates");
    ok &= check(progressive, "subscriber received the progressive device update");
    service.unsubscribe(subscription);
    const int before = updates.load();
    betweenUpdates.release();
    service.waitForIdle();
    const auto recovered = service.snapshot();
    ok &= check(!recovered.scanning, "successful refresh completion clears scanning");
    ok &= check(
        recovered.devices.size() == 1 && recovered.devices.front().displayName == "partial-result",
        "second refresh replaces stale results with its own device"
    );
    ok &= check(
        recovered.warnings == std::vector<std::string>{"provider partial failure"},
        "partial provider failure is reported"
    );
    ok &= check(updates == before, "unsubscribed listener receives no later updates");
    ok &= check(service.startRefresh(), "refresh recovers after a partial provider failure");
    service.waitForIdle();
    const auto afterRecovery = service.snapshot();
    ok &= check(
        afterRecovery.devices.size() == 1
            && afterRecovery.devices.front().displayName == "recovered-result",
        "recovery refresh publishes new results"
    );
    ok &= check(afterRecovery.warnings.empty(), "recovery clears prior provider warnings");
    ok &= check(service.startRefresh(), "empty-result refresh starts");
    service.waitForIdle();
    const auto empty = service.snapshot();
    ok &= check(
        empty.devices.empty() && !empty.scanning,
        "a completed empty refresh clears the previous devices"
    );
  }

  return ok ? 0 : 1;
}
