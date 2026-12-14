#include "net/discovery/network_discovery_merger.h"

#include <iostream>
#include <string>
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

  // 1. Cross-adapter merge by IP, MAC, and normalised hostname + transitive coalescing
  {
    NetworkDiscoveryMerger merger;
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.10"},
            .adapters = {"enp5s0"},
            .openPorts = {445, 2049},
        }
    );
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Avahi,
            .displayName = "Synology NAS",
            .hostnames = {"NAS.local."},
            .ipv4Addresses = {"192.168.1.10"},
            .adapters = {"wlan0"},
            .avahiServices = {"_smb._tcp"},
        }
    );
    // Separate IP on second adapter, linked by matching hostname
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::WsDiscovery,
            .hostnames = {"nas"},
            .ipv4Addresses = {"10.10.0.10"},
            .adapters = {"wg0"},
        }
    );
    ok &= check(merger.deviceCount() == 1, "merged across adapters by IP and hostname");

    const auto snap = merger.buildSnapshot();
    ok &= check(snap.devices.size() == 1, "snapshot has 1 merged device");
    if (snap.devices.size() == 1) {
      const auto& d = snap.devices[0];
      ok &= check(d.displayName == "Synology NAS", "explicit display name retained");
      ok &= check(d.ipv4Addresses.size() == 2, "all IPv4 addresses retained");
      ok &= check(d.adapters.size() == 3, "all adapter labels retained");
      ok &= check(d.kind == DeviceKind::FileServer, "classified as FileServer");
      ok &= check(!d.managementUrl.has_value(), "FileServer does not get managementUrl");
    }
  }

  // 2. Transitive coalescing when a later observation bridges two previously separate devices
  {
    NetworkDiscoveryMerger merger;
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.20"},
            .adapters = {"enp5s0"},
        }
    );
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Avahi,
            .hostnames = {"workstation-a"},
            .ipv6Addresses = {"fd00::20"},
            .adapters = {"wlan0"},
        }
    );
    ok &= check(merger.deviceCount() == 2, "two devices before bridging observation");

    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Neighbour,
            .hostnames = {"workstation-a.local"},
            .ipv4Addresses = {"192.168.1.20"},
            .macAddresses = {"00:11:22:33:44:20"},
            .adapters = {"enp5s0"},
        }
    );
    ok &= check(merger.deviceCount() == 1, "bridging observation coalesces into 1 device");
  }

  // 3. Separate devices remain separate when neither IP, MAC, nor hostname matches
  {
    NetworkDiscoveryMerger merger;
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.30"},
            .adapters = {"enp5s0"},
        }
    );
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.31"},
            .adapters = {"enp5s0"},
        }
    );
    ok &= check(merger.deviceCount() == 2, "distinct hosts remain separate");
  }

  // 4. Stale neighbour passive enrichment: never creates standalone device, enriches both before
  // and after
  {
    NetworkDiscoveryMerger merger;
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Neighbour,
            .ipv4Addresses = {"192.168.1.40"},
            .macAddresses = {"aa:bb:cc:dd:ee:40"},
            .adapters = {"enp5s0"},
            .activeReachability = false,
        }
    );
    ok &= check(merger.deviceCount() == 0, "stale neighbour does not create active device");

    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.40"},
            .adapters = {"enp5s0"},
            .openPorts = {}, // no open ports
        }
    );
    ok &= check(merger.deviceCount() == 1, "host without open ports retained");

    const auto snap = merger.buildSnapshot();
    ok &= check(
        snap.devices.size() == 1
            && snap.devices[0].macAddresses.size() == 1
            && snap.devices[0].macAddresses[0] == "aa:bb:cc:dd:ee:40",
        "passive MAC retroactively enriched active device"
    );
  }

  // 5. Conservative gateway/infrastructure classification vs ordinary web-port host
  {
    NetworkDiscoveryMerger merger;
    // Ordinary device with open web ports 80 and 443 -> NOT infrastructure, NO managementUrl
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.50"},
            .adapters = {"enp5s0"},
            .openPorts = {80, 443, 8080},
        }
    );
    // Gateway router with ports 80 and 443 -> Router + https:// managementUrl
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Routing,
            .ipv4Addresses = {"192.168.1.1"},
            .adapters = {"enp5s0"},
            .isGateway = true,
            .infrastructureHint = InfrastructureHint::Router,
        }
    );
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Nmap,
            .ipv4Addresses = {"192.168.1.1"},
            .adapters = {"enp5s0"},
            .openPorts = {80, 443},
        }
    );
    // Managed switch with port 8080 -> Switch + http://...:8080 managementUrl
    merger.addObservation(
        DiscoveryObservation{
            .source = DiscoverySource::Avahi,
            .displayName = "Core Switch",
            .ipv4Addresses = {"192.168.1.2"},
            .adapters = {"enp5s0"},
            .openPorts = {8080},
            .infrastructureHint = InfrastructureHint::Switch,
        }
    );

    const auto snap = merger.buildSnapshot(true, true, false, {"partial"});
    ok &= check(
        snap.scanning && snap.nmapAvailable && !snap.avahiAvailable,
        "snapshot status flags preserved"
    );
    ok &= check(snap.devices.size() == 3, "three devices in snapshot");
    if (snap.devices.size() == 3) {
      // Gateway sorts first
      ok &= check(
          snap.devices[0].kind == DeviceKind::Router && snap.devices[0].isGateway,
          "gateway sorted first as Router"
      );
      ok &= check(
          snap.devices[0].managementUrl == std::optional<std::string>("https://192.168.1.1"),
          "router prefers 443 https managementUrl"
      );

      const DiscoveredDevice* ordinary = nullptr;
      const DiscoveredDevice* sw = nullptr;
      for (const auto& d : snap.devices) {
        if (d.ipv4Addresses == std::vector<std::string>{"192.168.1.50"})
          ordinary = &d;
        else if (d.ipv4Addresses == std::vector<std::string>{"192.168.1.2"})
          sw = &d;
      }
      ok &= check(
          ordinary != nullptr
              && ordinary->kind == DeviceKind::Unknown
              && !ordinary->managementUrl.has_value(),
          "open web port alone does not set managementUrl or infrastructure kind"
      );
      ok &= check(
          sw != nullptr
              && sw->kind == DeviceKind::Switch
              && sw->managementUrl == std::optional<std::string>("http://192.168.1.2:8080"),
          "switch gets :8080 managementUrl"
      );
    }
  }

  return ok ? 0 : 1;
}
