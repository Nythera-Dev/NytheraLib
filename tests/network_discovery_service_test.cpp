#include "net/discovery/network_discovery_service.h"

#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>
#include <vector>

namespace {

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
    std::atomic<bool> gate{false};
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
              while (!gate.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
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
              while (!gate.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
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
              while (!gate.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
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
    // Wait briefly so coordinator enters scanning state before testing coalescing
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    ok &= check(!service.startRefresh(), "overlapping startRefresh coalesces and returns false");

    gate.store(true);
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
    NetworkDiscoveryService::Providers slowProviders{
        .readSystem = [] { return NetworkSystemSnapshot{}; },
        .runWsDiscovery =
            [](const std::atomic<bool>& cancel, const std::function<void(DiscoveryObservation)>&) {
              while (!cancel.load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
              return WsDiscoveryResult{};
            },
        .runNmap =
            [](const std::vector<AdapterInfo>&,
               const std::shared_ptr<std::atomic<bool>>& cancel,
               const std::function<void(DiscoveryObservation)>&) {
              while (!cancel->load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
              return NmapDiscoveryResult{};
            },
        .runAvahi =
            [](const std::shared_ptr<std::atomic<bool>>& cancel,
               const std::function<void(DiscoveryObservation)>&) {
              while (!cancel->load())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
              return AvahiDiscoveryResult{};
            },
        .isNmapAvailable = [] { return false; },
        .isAvahiAvailable = [] { return false; },
    };

    {
      NetworkDiscoveryService service(std::move(slowProviders));
      ok &= check(service.startRefresh(), "slow scan started");
      std::this_thread::sleep_for(std::chrono::milliseconds(15));
    } // destructor cancels & joins cleanly
  }

  return ok ? 0 : 1;
}
