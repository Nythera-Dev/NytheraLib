#include "net/discovery/network_interfaces.h"

#include <arpa/inet.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <linux/if_arp.h>
#include <linux/if_link.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <string>
#include <vector>

namespace {

  bool check(bool cond, const char* msg) {
    if (!cond)
      std::cerr << "FAIL: " << msg << '\n';
    return cond;
  }

  class NetlinkBufferBuilder {
  public:
    template <typename Header> std::size_t beginMessage(std::uint16_t type, const Header& header) {
      const std::size_t msgOffset = m_buf.size();
      nlmsghdr hdr{};
      hdr.nlmsg_type = type;
      hdr.nlmsg_flags = NLM_F_MULTI;
      appendAligned(&hdr, sizeof(hdr), NLMSG_ALIGNTO);
      appendAligned(&header, sizeof(header), RTA_ALIGNTO);
      return msgOffset;
    }

    void addAttr(std::uint16_t type, const void* data, std::size_t len) {
      rtattr rta{};
      rta.rta_type = type;
      rta.rta_len = static_cast<std::uint16_t>(sizeof(rtattr) + len);
      appendBytes(&rta, sizeof(rta));
      if (len > 0 && data != nullptr)
        appendBytes(data, len);
      const std::size_t total = sizeof(rtattr) + len;
      const std::size_t aligned =
          (total + RTA_ALIGNTO - 1U) & ~static_cast<std::size_t>(RTA_ALIGNTO - 1U);
      m_buf.resize(m_buf.size() + (aligned - total), std::byte{0});
    }

    std::size_t beginNestedAttr(std::uint16_t type) {
      const std::size_t attrOffset = m_buf.size();
      rtattr rta{};
      rta.rta_type = type;
      rta.rta_len = sizeof(rtattr);
      appendBytes(&rta, sizeof(rta));
      return attrOffset;
    }

    void endNestedAttr(std::size_t attrOffset) {
      rtattr rta{};
      std::memcpy(&rta, m_buf.data() + attrOffset, sizeof(rta));
      rta.rta_len = static_cast<std::uint16_t>(m_buf.size() - attrOffset);
      std::memcpy(m_buf.data() + attrOffset, &rta, sizeof(rta));
    }

    void endMessage(std::size_t msgOffset) {
      nlmsghdr hdr{};
      std::memcpy(&hdr, m_buf.data() + msgOffset, sizeof(hdr));
      hdr.nlmsg_len = static_cast<std::uint32_t>(m_buf.size() - msgOffset);
      std::memcpy(m_buf.data() + msgOffset, &hdr, sizeof(hdr));
      const std::size_t aligned =
          (hdr.nlmsg_len + NLMSG_ALIGNTO - 1U) & ~static_cast<std::size_t>(NLMSG_ALIGNTO - 1U);
      m_buf.resize(msgOffset + aligned, std::byte{0});
    }

    std::span<const std::byte> data() const { return m_buf; }

  private:
    void appendBytes(const void* data, std::size_t len) {
      const auto* bytes = static_cast<const std::byte*>(data);
      m_buf.insert(m_buf.end(), bytes, bytes + len);
    }

    void appendAligned(const void* data, std::size_t len, std::size_t align) {
      appendBytes(data, len);
      const std::size_t aligned = (len + align - 1U) & ~static_cast<std::size_t>(align - 1U);
      m_buf.resize(m_buf.size() + (aligned - len), std::byte{0});
    }

    std::vector<std::byte> m_buf;
  };

} // namespace

int main() {
  using namespace net::discovery;
  bool ok = true;

  // Normalisation helpers
  ok &= check(
      normalizeMacAddress("AA-BB-CC-11-22-33") == "aa:bb:cc:11:22:33",
      "normalise hyphenated uppercase MAC"
  );
  ok &= check(
      normalizeMacAddress(" 00:11:22:33:44:55 ") == "00:11:22:33:44:55",
      "normalise trimmed MAC"
  );
  ok &= check(normalizeMacAddress("00:00:00:00:00:00").empty(), "reject all-zero MAC");
  ok &= check(normalizeMacAddress("ff:ff:ff:ff:ff:ff").empty(), "reject broadcast MAC");
  ok &= check(normalizeMacAddress("not-a-mac").empty(), "reject malformed MAC");

  bool isV6 = false;
  ok &=
      check(normalizeIpAddress(" 192.168.1.5 ", &isV6) == "192.168.1.5" && !isV6, "normalise IPv4");
  ok &= check(
      normalizeIpAddress("fe80:0000:0000:0000::1%eth0", &isV6) == "fe80::1" && isV6,
      "normalise IPv6 with zone"
  );
  ok &= check(normalizeIpAddress("999.0.0.1").empty(), "reject invalid IP");

  ok &= check(normalizeHostname("NAS-Box.local.") == "nas-box", "normalise .local hostname");
  ok &= check(normalizeHostname("router.home.") == "router.home", "normalise trailing dot");
  ok &= check(normalizeHostname("localhost").empty(), "reject localhost");
  ok &= check(normalizeHostname("192.168.1.1").empty(), "reject IP literal as hostname");

  // Adapter classification (distinguish virtual rather than excluding)
  ok &= check(
      classifyAdapterKind("lo", "", true, false, true) == AdapterKind::Loopback,
      "loopback adapter"
  );
  ok &= check(
      classifyAdapterKind("wlan0", "", false, true, false) == AdapterKind::Wireless,
      "wireless adapter"
  );
  ok &= check(
      classifyAdapterKind("enp5s0", "", false, false, false) == AdapterKind::Ethernet,
      "ethernet adapter"
  );
  ok &= check(
      classifyAdapterKind("docker0", "bridge", false, false, true) == AdapterKind::Bridge,
      "bridge adapter"
  );
  ok &= check(
      classifyAdapterKind("wg0", "wireguard", false, false, true) == AdapterKind::Virtual,
      "wireguard classified as virtual"
  );
  ok &= check(
      classifyAdapterKind("vnet1", "tun", false, false, true) == AdapterKind::Virtual,
      "libvirt/QEMU TAP vnet1 classified as virtual"
  );
  ok &= check(
      classifyAdapterKind("veth123", "veth", false, false, true) == AdapterKind::Virtual,
      "veth virtual adapter"
  );

  // Nmap CIDR bounding: <= /22 normal, < /22 clamped to host's /22
  ok &= check(computeNmapScanCidr("192.168.1.42", 24) == "192.168.1.0/24", "/24 preserved");
  ok &= check(computeNmapScanCidr("192.168.5.42", 22) == "192.168.4.0/22", "/22 preserved");
  ok &=
      check(computeNmapScanCidr("10.20.33.77", 16) == "10.20.32.0/22", "/16 clamped to local /22");
  ok &= check(computeNmapScanCidr("10.0.5.12", 8) == "10.0.4.0/22", "/8 clamped to local /22");
  ok &= check(computeNmapScanCidr("192.168.1.9", 30) == "192.168.1.8/30", "/30 preserved");
  ok &= check(!computeNmapScanCidr("127.0.0.1", 8).has_value(), "loopback rejected for Nmap");
  ok &= check(!computeNmapScanCidr("169.254.1.2", 16).has_value(), "link-local rejected for Nmap");
  ok &= check(!computeNmapScanCidr("fe80::1", 64).has_value(), "IPv6 rejected for IPv4 CIDR");

  // Synthetic Netlink link parsing
  {
    NetlinkBufferBuilder builder;
    ifinfomsg ifi{};
    ifi.ifi_index = 2;
    ifi.ifi_type = ARPHRD_ETHER;
    ifi.ifi_flags = IFF_UP | IFF_RUNNING;
    const auto msg = builder.beginMessage(RTM_NEWLINK, ifi);
    builder.addAttr(IFLA_IFNAME, "enp5s0", 7);
    const std::array<std::byte, 6> mac{
        std::byte{0x10},
        std::byte{0x20},
        std::byte{0x30},
        std::byte{0x40},
        std::byte{0x50},
        std::byte{0x60}
    };
    builder.addAttr(IFLA_ADDRESS, mac.data(), mac.size());
    builder.endMessage(msg);

    ifinfomsg br{};
    br.ifi_index = 3;
    br.ifi_type = ARPHRD_ETHER;
    br.ifi_flags = IFF_UP;
    const auto msg2 = builder.beginMessage(RTM_NEWLINK, br);
    builder.addAttr(IFLA_IFNAME, "virbr0", 7);
    const auto linkInfo = builder.beginNestedAttr(IFLA_LINKINFO);
    builder.addAttr(IFLA_INFO_KIND, "bridge", 7);
    builder.endNestedAttr(linkInfo);
    builder.endMessage(msg2);

    std::vector<AdapterInfo> adapters;
    parseNetlinkLinks(builder.data(), adapters);
    ok &= check(adapters.size() == 2, "parsed 2 netlink links");
    if (adapters.size() == 2) {
      ok &= check(
          adapters[0].name == "enp5s0" && adapters[0].macAddress == "10:20:30:40:50:60",
          "link 0 name and MAC"
      );
      ok &= check(
          adapters[0].kind == AdapterKind::Ethernet && !adapters[0].isVirtual,
          "link 0 physical ethernet"
      );
      ok &= check(
          adapters[1].name == "virbr0"
              && adapters[1].kind == AdapterKind::Bridge
              && adapters[1].isVirtual,
          "link 1 virtual bridge preserved"
      );
    }
  }

  // Synthetic Netlink address, route, and neighbour parsing + truncated buffer safety
  {
    NetlinkBufferBuilder addrBuf;
    ifaddrmsg ifa{};
    ifa.ifa_family = AF_INET;
    ifa.ifa_prefixlen = 24;
    ifa.ifa_index = 2;
    const auto msg = addrBuf.beginMessage(RTM_NEWADDR, ifa);
    in_addr local{};
    inet_pton(AF_INET, "192.168.1.50", &local);
    addrBuf.addAttr(IFA_LOCAL, &local, sizeof(local));
    addrBuf.endMessage(msg);

    std::unordered_map<std::uint32_t, std::vector<SubnetPrefix>> addrs;
    parseNetlinkAddresses(addrBuf.data(), addrs);
    ok &= check(
        addrs[2].size() == 1
            && addrs[2][0].address == "192.168.1.50"
            && addrs[2][0].prefixLength == 24,
        "parsed netlink IPv4 address"
    );

    NetlinkBufferBuilder routeBuf;
    rtmsg rtm{};
    rtm.rtm_family = AF_INET;
    rtm.rtm_dst_len = 0;
    rtm.rtm_table = RT_TABLE_MAIN;
    rtm.rtm_type = RTN_UNICAST;
    const auto rmsg = routeBuf.beginMessage(RTM_NEWROUTE, rtm);
    in_addr gw{};
    inet_pton(AF_INET, "192.168.1.1", &gw);
    routeBuf.addAttr(RTA_GATEWAY, &gw, sizeof(gw));
    std::uint32_t oif = 2;
    routeBuf.addAttr(RTA_OIF, &oif, sizeof(oif));
    routeBuf.endMessage(rmsg);

    std::vector<RouteEntry> routes;
    parseNetlinkRoutes(routeBuf.data(), routes);
    ok &= check(
        routes.size() == 1
            && routes[0].isDefault
            && routes[0].gateway == "192.168.1.1"
            && routes[0].ifIndex == 2,
        "parsed netlink default route"
    );

    NetlinkBufferBuilder neighBuf;
    ndmsg ndm{};
    ndm.ndm_family = AF_INET;
    ndm.ndm_ifindex = 2;
    ndm.ndm_state = NUD_REACHABLE;
    ndm.ndm_flags = NTF_ROUTER;
    const auto nmsg1 = neighBuf.beginMessage(RTM_NEWNEIGH, ndm);
    neighBuf.addAttr(NDA_DST, &gw, sizeof(gw));
    const std::array<std::byte, 6> gwMac{
        std::byte{0xaa},
        std::byte{0xbb},
        std::byte{0xcc},
        std::byte{0xdd},
        std::byte{0xee},
        std::byte{0x01}
    };
    neighBuf.addAttr(NDA_LLADDR, gwMac.data(), gwMac.size());
    neighBuf.endMessage(nmsg1);

    ndmsg staleNdm{};
    staleNdm.ndm_family = AF_INET;
    staleNdm.ndm_ifindex = 2;
    staleNdm.ndm_state = NUD_STALE;
    const auto nmsg2 = neighBuf.beginMessage(RTM_NEWNEIGH, staleNdm);
    in_addr staleIp{};
    inet_pton(AF_INET, "192.168.1.99", &staleIp);
    neighBuf.addAttr(NDA_DST, &staleIp, sizeof(staleIp));
    neighBuf.endMessage(nmsg2);

    ndmsg noarpNdm{};
    noarpNdm.ndm_family = AF_INET;
    noarpNdm.ndm_ifindex = 2;
    noarpNdm.ndm_state = NUD_NOARP;
    const auto nmsg3 = neighBuf.beginMessage(RTM_NEWNEIGH, noarpNdm);
    in_addr mcastIp{};
    inet_pton(AF_INET, "224.0.0.251", &mcastIp);
    neighBuf.addAttr(NDA_DST, &mcastIp, sizeof(mcastIp));
    neighBuf.endMessage(nmsg3);

    ndmsg noarpBcastNdm{};
    noarpBcastNdm.ndm_family = AF_INET;
    noarpBcastNdm.ndm_ifindex = 2;
    noarpBcastNdm.ndm_state = NUD_NOARP;
    const auto nmsg4 = neighBuf.beginMessage(RTM_NEWNEIGH, noarpBcastNdm);
    in_addr bcastIp{};
    inet_pton(AF_INET, "192.168.50.255", &bcastIp);
    neighBuf.addAttr(NDA_DST, &bcastIp, sizeof(bcastIp));
    neighBuf.endMessage(nmsg4);

    ndmsg noneNdm{};
    noneNdm.ndm_family = AF_INET;
    noneNdm.ndm_ifindex = 2;
    noneNdm.ndm_state = NUD_NONE;
    const auto nmsg5 = neighBuf.beginMessage(RTM_NEWNEIGH, noneNdm);
    in_addr noneIp{};
    inet_pton(AF_INET, "192.168.1.123", &noneIp);
    neighBuf.addAttr(NDA_DST, &noneIp, sizeof(noneIp));
    neighBuf.endMessage(nmsg5);

    std::vector<NeighbourEntry> neighs;
    parseNetlinkNeighbours(neighBuf.data(), neighs);
    ok &= check(
        neighs.size() == 2 && neighs[0].isRouter && neighs[0].state == NeighbourState::Reachable,
        "parsed reachable router neighbour and filtered NOARP/NONE"
    );
    ok &= check(
        neighs[1].state == NeighbourState::Stale && neighs[1].ipAddress == "192.168.1.99",
        "parsed stale neighbour"
    );

    // Truncated buffer should not crash or emit partial junk
    std::vector<AdapterInfo> emptyAdapters;
    const auto truncated = addrBuf.data().subspan(0, 8);
    parseNetlinkLinks(truncated, emptyAdapters);
    ok &= check(emptyAdapters.empty(), "truncated netlink buffer safely ignored");
  }

  // System snapshot -> observations
  {
    NetworkSystemSnapshot sys;
    sys.adapters.push_back(AdapterInfo{.ifIndex = 1, .name = "lo", .isLoopback = true});
    sys.adapters.push_back(AdapterInfo{.ifIndex = 2, .name = "enp5s0", .isLoopback = false});
    sys.routes.push_back(
        RouteEntry{
            .ifIndex = 2,
            .adapterName = "enp5s0",
            .gateway = "192.168.1.1",
            .isDefault = true
        }
    );
    sys.neighbours.push_back(
        NeighbourEntry{
            .ifIndex = 2,
            .adapterName = "enp5s0",
            .ipAddress = "192.168.1.99",
            .macAddress = "00:11:22:33:44:99",
            .state = NeighbourState::Stale,
        }
    );
    sys.neighbours.push_back(
        NeighbourEntry{
            .ifIndex = 1,
            .adapterName = "lo",
            .ipAddress = "127.0.0.1",
            .state = NeighbourState::Permanent,
        }
    );

    const auto obs = observationsFromSystemSnapshot(sys);
    ok &= check(obs.size() == 2, "loopback neighbour excluded, route + stale neighbour emitted");
    if (obs.size() == 2) {
      ok &= check(
          obs[0].source == DiscoverySource::Routing
              && obs[0].isGateway
              && obs[0].activeReachability,
          "routing gateway observation active"
      );
      ok &= check(
          obs[1].source == DiscoverySource::Neighbour && !obs[1].activeReachability,
          "stale neighbour marked passive"
      );
    }
  }

  return ok ? 0 : 1;
}
