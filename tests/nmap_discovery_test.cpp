#include "net/discovery/nmap_discovery.h"

#include <iostream>
#include <string>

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

  // 1. collectNmapScanTargets: running physical + virtual kept, down/loopback skipped, /16 clamped
  // to /22, deduped
  {
    std::vector<AdapterInfo> adapters{
        AdapterInfo{
            .ifIndex = 1,
            .name = "lo",
            .isUp = true,
            .isRunning = true,
            .isLoopback = true,
            .subnets = {SubnetPrefix{.address = "127.0.0.1", .prefixLength = 8, .ipv6 = false}},
        },
        AdapterInfo{
            .ifIndex = 2,
            .name = "eno1",
            .isUp = true,
            .isRunning = true,
            .isLoopback = false,
            .subnets =
                {
                    SubnetPrefix{.address = "192.168.50.69", .prefixLength = 24, .ipv6 = false},
                    SubnetPrefix{.address = "fe80::1", .prefixLength = 64, .ipv6 = true},
                },
        },
        AdapterInfo{
            .ifIndex = 3,
            .name = "wlan0",
            .isUp = false,
            .isRunning = false,
            .isLoopback = false,
            .subnets = {SubnetPrefix{.address = "192.168.1.10", .prefixLength = 24, .ipv6 = false}},
        },
        AdapterInfo{
            .ifIndex = 6,
            .name = "docker0",
            .isUp = true,
            .isRunning = true,
            .isLoopback = false,
            .isVirtual = true,
            .subnets = {SubnetPrefix{.address = "172.17.0.1", .prefixLength = 16, .ipv6 = false}},
        },
    };
    const auto targets = collectNmapScanTargets(adapters);
    ok &= check(
        targets.size() == 1,
        "only physical active eno1 target collected (virtual docker0 excluded)"
    );
    if (targets.size() == 1) {
      ok &= check(
          targets[0].adapterName == "eno1" && targets[0].cidr == "192.168.50.0/24",
          "eno1 /24 target"
      );
    }
  }

  // 2. parseNmapHostDiscoveryXml: up hosts retained (no ports), down hosts skipped, DTD rejected
  {
    const char* xml = R"(<?xml version="1.0" encoding="UTF-8"?>
      <!DOCTYPE nmaprun>
      <nmaprun scanner="nmap" args="nmap -sn -oX - 192.168.50.0/24">
        <host>
          <status state="up" reason="syn-ack"/>
          <address addr="192.168.50.11" addrtype="ipv4"/>
          <address addr="00:f6:20:e4:7f:e2" addrtype="mac"/>
          <hostnames>
            <hostname name="nas-box.local" type="PTR"/>
          </hostnames>
        </host>
        <host>
          <status state="down" reason="no-response"/>
          <address addr="192.168.50.99" addrtype="ipv4"/>
        </host>
        <host>
          <status state="up" reason="conn-refused"/>
          <address addr="192.168.50.39" addrtype="ipv4"/>
        </host>
      </nmaprun>)";

    const auto obs = parseNmapHostDiscoveryXml(xml, "eno1");
    ok &= check(obs.size() == 2, "2 up hosts parsed, 1 down host skipped");
    if (obs.size() == 2) {
      ok &= check(
          obs[0].source == DiscoverySource::Nmap && obs[0].openPorts.empty(),
          "no port scan results"
      );
      ok &= check(obs[0].ipv4Addresses == std::vector<std::string>{"192.168.50.11"}, "host 0 IPv4");
      ok &=
          check(obs[0].macAddresses == std::vector<std::string>{"00:f6:20:e4:7f:e2"}, "host 0 MAC");
      ok &= check(
          obs[0].hostnames == std::vector<std::string>{"nas-box"},
          "host 0 normalised hostname"
      );
      ok &= check(obs[0].adapters == std::vector<std::string>{"eno1"}, "host 0 adapter");
      ok &= check(
          obs[1].ipv4Addresses == std::vector<std::string>{"192.168.50.39"},
          "host 1 without ports retained"
      );
    }

    const char* dtdXml =
        R"(<!DOCTYPE nmaprun [ <!ENTITY xxe "bad"> ]><nmaprun><host><status state="up"/><address addr="192.168.50.1" addrtype="ipv4"/></host></nmaprun>)";
    ok &= check(parseNmapHostDiscoveryXml(dtdXml).empty(), "DTD with ENTITY rejected");

    const char* otherDoctypeXml =
        R"(<!DOCTYPE other><nmaprun><host><status state="up"/><address addr="192.168.50.1" addrtype="ipv4"/></host></nmaprun>)";
    ok &= check(parseNmapHostDiscoveryXml(otherDoctypeXml).empty(), "non-nmaprun DOCTYPE rejected");

    const char* extDoctypeXml =
        R"(<!DOCTYPE nmaprun SYSTEM "http://example.com/nmap.dtd"><nmaprun><host><status state="up"/><address addr="192.168.50.1" addrtype="ipv4"/></host></nmaprun>)";
    ok &=
        check(parseNmapHostDiscoveryXml(extDoctypeXml).empty(), "external SYSTEM DOCTYPE rejected");
  }

  return ok ? 0 : 1;
}
