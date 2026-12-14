#include "net/discovery/network_interfaces.h"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <linux/if_arp.h>
#include <linux/if_link.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <unordered_set>

namespace net::discovery {
  namespace {

    constexpr std::size_t kNetlinkRecvBufferBytes = 65536;

    std::string asciiLower(std::string_view text) {
      std::string out;
      out.reserve(text.size());
      for (const char ch : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      return out;
    }

    std::string_view trimWhitespace(std::string_view text) {
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())))
        text.remove_prefix(1);
      while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
        text.remove_suffix(1);
      return text;
    }

    int hexVal(char ch) {
      if (ch >= '0' && ch <= '9')
        return ch - '0';
      if (ch >= 'a' && ch <= 'f')
        return 10 + (ch - 'a');
      if (ch >= 'A' && ch <= 'F')
        return 10 + (ch - 'A');
      return -1;
    }

    std::string formatMacBytes(std::span<const std::byte> bytes) {
      if (bytes.size() != 6)
        return {};
      bool allZero = true;
      bool allBroadcast = true;
      for (const std::byte b : bytes) {
        const auto v = static_cast<unsigned char>(b);
        if (v != 0x00U)
          allZero = false;
        if (v != 0xFFU)
          allBroadcast = false;
      }
      if (allZero || allBroadcast)
        return {};

      static constexpr char kHex[] = "0123456789abcdef";
      std::string out;
      out.reserve(17);
      for (std::size_t i = 0; i < 6; ++i) {
        if (i > 0)
          out.push_back(':');
        const auto v = static_cast<unsigned char>(bytes[i]);
        out.push_back(kHex[(v >> 4U) & 0x0FU]);
        out.push_back(kHex[v & 0x0FU]);
      }
      return out;
    }

    std::string formatIpBytes(int family, std::span<const std::byte> bytes) {
      if (family == AF_INET && bytes.size() == sizeof(in_addr)) {
        in_addr addr{};
        std::memcpy(&addr, bytes.data(), sizeof(addr));
        char buf[INET_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET, &addr, buf, sizeof(buf)) != nullptr)
          return std::string(buf);
      } else if (family == AF_INET6 && bytes.size() == sizeof(in6_addr)) {
        in6_addr addr{};
        std::memcpy(&addr, bytes.data(), sizeof(addr));
        char buf[INET6_ADDRSTRLEN]{};
        if (inet_ntop(AF_INET6, &addr, buf, sizeof(buf)) != nullptr)
          return std::string(buf);
      }
      return {};
    }

    std::string extractRtAttrString(std::span<const std::byte> payload) {
      if (payload.empty())
        return {};
      std::size_t len = 0;
      while (len < payload.size() && payload[len] != std::byte{0})
        ++len;
      return std::string(reinterpret_cast<const char*>(payload.data()), len);
    }

    template <typename Callback>
    void forEachRtAttr(std::span<const std::byte> attrs, Callback&& cb) {
      std::size_t offset = 0;
      while (offset + sizeof(rtattr) <= attrs.size()) {
        rtattr rta{};
        std::memcpy(&rta, attrs.data() + offset, sizeof(rta));
        if (rta.rta_len < sizeof(rtattr) || offset + rta.rta_len > attrs.size())
          break;
        const std::size_t payloadOffset = offset + sizeof(rtattr);
        const std::size_t payloadLen = static_cast<std::size_t>(rta.rta_len) - sizeof(rtattr);
        cb(rta.rta_type, attrs.subspan(payloadOffset, payloadLen));
        const std::size_t alignedLen = (static_cast<std::size_t>(rta.rta_len) + RTA_ALIGNTO - 1U)
            & ~static_cast<std::size_t>(RTA_ALIGNTO - 1U);
        if (alignedLen == 0 || alignedLen > attrs.size() - offset)
          break;
        offset += alignedLen;
      }
    }

    template <typename Callback>
    void forEachNlMsg(std::span<const std::byte> buffer, Callback&& cb) {
      std::size_t offset = 0;
      while (offset + sizeof(nlmsghdr) <= buffer.size()) {
        nlmsghdr hdr{};
        std::memcpy(&hdr, buffer.data() + offset, sizeof(hdr));
        if (hdr.nlmsg_len < sizeof(nlmsghdr) || offset + hdr.nlmsg_len > buffer.size())
          break;
        const std::size_t payloadOffset = offset + sizeof(nlmsghdr);
        const std::size_t payloadLen = static_cast<std::size_t>(hdr.nlmsg_len) - sizeof(nlmsghdr);
        cb(hdr, buffer.subspan(payloadOffset, payloadLen));
        const std::size_t alignedLen =
            (static_cast<std::size_t>(hdr.nlmsg_len) + NLMSG_ALIGNTO - 1U)
            & ~static_cast<std::size_t>(NLMSG_ALIGNTO - 1U);
        if (alignedLen == 0 || alignedLen > buffer.size() - offset)
          break;
        offset += alignedLen;
      }
    }

    NeighbourState mapNeighbourState(std::uint16_t state) noexcept {
      if (state & NUD_PERMANENT)
        return NeighbourState::Permanent;
      if (state & NUD_REACHABLE)
        return NeighbourState::Reachable;
      if (state & NUD_DELAY)
        return NeighbourState::Delay;
      if (state & NUD_PROBE)
        return NeighbourState::Probe;
      if (state & NUD_STALE)
        return NeighbourState::Stale;
      if (state & NUD_INCOMPLETE)
        return NeighbourState::Incomplete;
      if (state & NUD_FAILED)
        return NeighbourState::Failed;
      return NeighbourState::Unknown;
    }

    bool isLinkLocalOrMulticastIp(std::string_view ip, bool ipv6) {
      if (ipv6) {
        in6_addr addr{};
        if (inet_pton(AF_INET6, std::string(ip).c_str(), &addr) != 1)
          return false;
        if (IN6_IS_ADDR_LOOPBACK(&addr)
            || IN6_IS_ADDR_MULTICAST(&addr)
            || IN6_IS_ADDR_UNSPECIFIED(&addr))
          return true;
        return false;
      }
      in_addr addr{};
      if (inet_pton(AF_INET, std::string(ip).c_str(), &addr) != 1)
        return false;
      const std::uint32_t hostOrder = ntohl(addr.s_addr);
      if ((hostOrder & 0xFF000000U) == 0x7F000000U) // 127.0.0.0/8
        return true;
      if ((hostOrder & 0xF0000000U) == 0xE0000000U) // 224.0.0.0/4 multicast
        return true;
      if (hostOrder == 0U || hostOrder == 0xFFFFFFFFU)
        return true;
      return false;
    }

    std::string buildAdapterDisplayLabel(const AdapterInfo& adapter) {
      std::string kindLabel;
      switch (adapter.kind) {
      case AdapterKind::Ethernet:
        kindLabel = "Ethernet";
        break;
      case AdapterKind::Wireless:
        kindLabel = "Wi-Fi";
        break;
      case AdapterKind::Bridge:
        kindLabel = "Bridge";
        break;
      case AdapterKind::Vlan:
        kindLabel = "VLAN";
        break;
      case AdapterKind::Virtual:
        kindLabel = "Virtual";
        break;
      case AdapterKind::Loopback:
        kindLabel = "Loopback";
        break;
      case AdapterKind::Unknown:
        break;
      }
      if (kindLabel.empty())
        return adapter.name;
      return kindLabel + " (" + adapter.name + ")";
    }

    bool dumpNetlinkTable(
        int fd,
        std::uint16_t nlmsgType,
        std::uint32_t seq,
        std::vector<std::byte>& out,
        std::string& error
    ) {
      struct {
        nlmsghdr hdr{};
        rtgenmsg gen{};
      } req{};
      req.hdr.nlmsg_len = sizeof(req);
      req.hdr.nlmsg_type = nlmsgType;
      req.hdr.nlmsg_flags = NLM_F_REQUEST | NLM_F_DUMP;
      req.hdr.nlmsg_seq = seq;
      req.gen.rtgen_family = AF_UNSPEC;

      if (::send(fd, &req, sizeof(req), 0) < 0) {
        error = std::strerror(errno);
        return false;
      }

      out.clear();
      std::vector<std::byte> chunk(kNetlinkRecvBufferBytes);
      bool done = false;
      while (!done) {
        const ssize_t received = ::recv(fd, chunk.data(), chunk.size(), 0);
        if (received < 0) {
          if (errno == EINTR)
            continue;
          error = std::strerror(errno);
          return false;
        }
        if (received == 0)
          break;
        const auto view =
            std::span<const std::byte>(chunk.data(), static_cast<std::size_t>(received));
        bool sawError = false;
        forEachNlMsg(view, [&](const nlmsghdr& hdr, std::span<const std::byte> payload) {
          if (hdr.nlmsg_seq != seq)
            return;
          if (hdr.nlmsg_type == NLMSG_DONE) {
            done = true;
            return;
          }
          if (hdr.nlmsg_type == NLMSG_ERROR) {
            if (payload.size() >= sizeof(nlmsgerr)) {
              nlmsgerr err{};
              std::memcpy(&err, payload.data(), sizeof(err));
              if (err.error != 0) {
                error = std::strerror(-err.error);
                sawError = true;
              } else {
                done = true;
              }
            }
            return;
          }
          const auto* rawStart = reinterpret_cast<const std::byte*>(&hdr);
          // Re-copy from view at current message boundaries:
          (void)rawStart;
        });
        // Append the raw Netlink bytes directly; parsers filter by nlmsg_type and stop at
        // NLMSG_DONE.
        out.insert(out.end(), view.begin(), view.end());
        if (sawError)
          return false;
      }
      return true;
    }

  } // namespace

  std::string normalizeMacAddress(std::string_view mac) {
    mac = trimWhitespace(mac);
    if (mac.size() != 17)
      return {};
    const char sep = mac[2];
    if (sep != ':' && sep != '-')
      return {};

    std::array<std::byte, 6> bytes{};
    for (std::size_t i = 0; i < 6; ++i) {
      const std::size_t pos = i * 3;
      if (i > 0 && mac[pos - 1] != sep)
        return {};
      const int hi = hexVal(mac[pos]);
      const int lo = hexVal(mac[pos + 1]);
      if (hi < 0 || lo < 0)
        return {};
      bytes[i] = static_cast<std::byte>((hi << 4) | lo);
    }
    return formatMacBytes(bytes);
  }

  std::string normalizeIpAddress(std::string_view ip, bool* isIpv6) {
    ip = trimWhitespace(ip);
    if (ip.empty())
      return {};
    const auto zonePos = ip.find('%');
    if (zonePos != std::string_view::npos)
      ip = ip.substr(0, zonePos);
    if (ip.empty() || ip.size() >= INET6_ADDRSTRLEN)
      return {};

    const std::string candidate(ip);
    in_addr v4{};
    if (inet_pton(AF_INET, candidate.c_str(), &v4) == 1) {
      char buf[INET_ADDRSTRLEN]{};
      if (inet_ntop(AF_INET, &v4, buf, sizeof(buf)) != nullptr) {
        if (isIpv6 != nullptr)
          *isIpv6 = false;
        return std::string(buf);
      }
    }

    in6_addr v6{};
    if (inet_pton(AF_INET6, candidate.c_str(), &v6) == 1) {
      char buf[INET6_ADDRSTRLEN]{};
      if (inet_ntop(AF_INET6, &v6, buf, sizeof(buf)) != nullptr) {
        if (isIpv6 != nullptr)
          *isIpv6 = true;
        return std::string(buf);
      }
    }
    return {};
  }

  std::string normalizeHostname(std::string_view hostname) {
    hostname = trimWhitespace(hostname);
    if (hostname.empty())
      return {};

    std::string out = asciiLower(hostname);
    while (!out.empty() && out.back() == '.')
      out.pop_back();
    constexpr std::string_view kLocalSuffix = ".local";
    if (out.size() > kLocalSuffix.size() && out.ends_with(kLocalSuffix))
      out.resize(out.size() - kLocalSuffix.size());
    while (!out.empty() && out.back() == '.')
      out.pop_back();

    if (out.empty() || out == "localhost" || out == "localhost.localdomain")
      return {};
    if (!normalizeIpAddress(out).empty())
      return {};
    return out;
  }

  AdapterKind classifyAdapterKind(
      std::string_view ifName,
      std::string_view linkInfoKind,
      bool isLoopback,
      bool isWireless,
      bool isSysfsVirtual
  ) {
    if (isLoopback || ifName == "lo")
      return AdapterKind::Loopback;

    const std::string lowerKind = asciiLower(linkInfoKind);
    const std::string lowerName = asciiLower(ifName);

    if (lowerKind == "bridge"
        || lowerName.starts_with("br")
        || lowerName.starts_with("virbr")
        || lowerName.starts_with("docker"))
      return AdapterKind::Bridge;
    if (lowerKind == "vlan")
      return AdapterKind::Vlan;
    if (isWireless)
      return AdapterKind::Wireless;
    if (isSysfsVirtual
        || lowerKind == "veth"
        || lowerKind == "dummy"
        || lowerKind == "macvlan"
        || lowerKind == "ipvlan"
        || lowerKind == "tun"
        || lowerKind == "tap"
        || lowerKind == "wireguard"
        || lowerName.starts_with("veth")
        || lowerName.starts_with("vnet")
        || lowerName.starts_with("wg")
        || lowerName.starts_with("tun")
        || lowerName.starts_with("tap"))
      return AdapterKind::Virtual;
    if (!isSysfsVirtual && (lowerName.starts_with("wl") || lowerName.starts_with("wlan")))
      return AdapterKind::Wireless;
    return AdapterKind::Ethernet;
  }

  std::optional<std::string>
  computeNmapScanCidr(std::string_view ipv4Address, std::uint8_t prefixLength) {
    if (prefixLength == 0 || prefixLength > 32)
      return std::nullopt;
    bool isIpv6 = false;
    const std::string normalized = normalizeIpAddress(ipv4Address, &isIpv6);
    if (normalized.empty() || isIpv6)
      return std::nullopt;

    in_addr addr{};
    if (inet_pton(AF_INET, normalized.c_str(), &addr) != 1)
      return std::nullopt;

    const std::uint32_t hostOrder = ntohl(addr.s_addr);
    const std::uint8_t topOctet = static_cast<std::uint8_t>((hostOrder >> 24U) & 0xFFU);
    const std::uint16_t topTwo = static_cast<std::uint16_t>((hostOrder >> 16U) & 0xFFFFU);
    if (topOctet == 0U || topOctet == 127U || topOctet >= 224U || topTwo == 0xA9FEU)
      return std::nullopt;

    const std::uint8_t effectivePrefix = prefixLength < 22 ? 22 : prefixLength;
    const std::uint32_t mask = effectivePrefix == 32
        ? 0xFFFFFFFFU
        : (0xFFFFFFFFU << static_cast<unsigned>(32U - effectivePrefix));
    const std::uint32_t netOrder = htonl(hostOrder & mask);

    in_addr netAddr{};
    netAddr.s_addr = netOrder;
    char buf[INET_ADDRSTRLEN]{};
    if (inet_ntop(AF_INET, &netAddr, buf, sizeof(buf)) == nullptr)
      return std::nullopt;
    return std::string(buf) + "/" + std::to_string(effectivePrefix);
  }

  void parseNetlinkLinks(std::span<const std::byte> buffer, std::vector<AdapterInfo>& out) {
    forEachNlMsg(buffer, [&](const nlmsghdr& hdr, std::span<const std::byte> payload) {
      if (hdr.nlmsg_type != RTM_NEWLINK || payload.size() < sizeof(ifinfomsg))
        return;
      ifinfomsg info{};
      std::memcpy(&info, payload.data(), sizeof(info));

      AdapterInfo adapter;
      adapter.ifIndex = static_cast<std::uint32_t>(info.ifi_index);
      adapter.isUp = (info.ifi_flags & IFF_UP) != 0;
      adapter.isRunning = (info.ifi_flags & IFF_RUNNING) != 0;
      adapter.isLoopback = (info.ifi_flags & IFF_LOOPBACK) != 0 || info.ifi_type == ARPHRD_LOOPBACK;

      std::string linkInfoKind;
      forEachRtAttr(
          payload.subspan(sizeof(ifinfomsg)),
          [&](std::uint16_t type, std::span<const std::byte> attr) {
            if (type == IFLA_IFNAME) {
              adapter.name = extractRtAttrString(attr);
            } else if (type == IFLA_ADDRESS) {
              adapter.macAddress = formatMacBytes(attr);
            } else if (type == IFLA_LINKINFO) {
              forEachRtAttr(attr, [&](std::uint16_t subType, std::span<const std::byte> subAttr) {
                if (subType == IFLA_INFO_KIND)
                  linkInfoKind = extractRtAttrString(subAttr);
              });
            }
          }
      );

      if (adapter.name.empty() || adapter.ifIndex == 0)
        return;
      adapter.kind = classifyAdapterKind(
          adapter.name,
          linkInfoKind,
          adapter.isLoopback,
          false,
          !linkInfoKind.empty()
      );
      adapter.isVirtual = adapter.kind == AdapterKind::Virtual
          || adapter.kind == AdapterKind::Bridge
          || adapter.kind == AdapterKind::Vlan
          || adapter.kind == AdapterKind::Loopback;
      adapter.displayLabel = buildAdapterDisplayLabel(adapter);
      out.push_back(std::move(adapter));
    });
  }

  void parseNetlinkAddresses(
      std::span<const std::byte> buffer,
      std::unordered_map<std::uint32_t, std::vector<SubnetPrefix>>& out
  ) {
    forEachNlMsg(buffer, [&](const nlmsghdr& hdr, std::span<const std::byte> payload) {
      if (hdr.nlmsg_type != RTM_NEWADDR || payload.size() < sizeof(ifaddrmsg))
        return;
      ifaddrmsg info{};
      std::memcpy(&info, payload.data(), sizeof(info));
      if (info.ifa_family != AF_INET && info.ifa_family != AF_INET6)
        return;

      std::string localIp;
      std::string peerOrAddrIp;
      forEachRtAttr(
          payload.subspan(sizeof(ifaddrmsg)),
          [&](std::uint16_t type, std::span<const std::byte> attr) {
            if (type == IFA_LOCAL)
              localIp = formatIpBytes(info.ifa_family, attr);
            else if (type == IFA_ADDRESS)
              peerOrAddrIp = formatIpBytes(info.ifa_family, attr);
          }
      );

      const std::string chosen = !localIp.empty() ? localIp : peerOrAddrIp;
      if (chosen.empty())
        return;

      SubnetPrefix prefix;
      prefix.address = chosen;
      prefix.prefixLength = info.ifa_prefixlen;
      prefix.ipv6 = info.ifa_family == AF_INET6;

      auto& list = out[info.ifa_index];
      if (std::ranges::find(list, prefix) == list.end())
        list.push_back(std::move(prefix));
    });
  }

  void parseNetlinkRoutes(std::span<const std::byte> buffer, std::vector<RouteEntry>& out) {
    forEachNlMsg(buffer, [&](const nlmsghdr& hdr, std::span<const std::byte> payload) {
      if (hdr.nlmsg_type != RTM_NEWROUTE || payload.size() < sizeof(rtmsg))
        return;
      rtmsg info{};
      std::memcpy(&info, payload.data(), sizeof(info));
      if (info.rtm_family != AF_INET && info.rtm_family != AF_INET6)
        return;
      if (info.rtm_table != RT_TABLE_MAIN)
        return;
      if (info.rtm_type != RTN_UNICAST)
        return;

      RouteEntry entry;
      entry.prefixLength = info.rtm_dst_len;
      entry.ipv6 = info.rtm_family == AF_INET6;
      entry.isDefault = info.rtm_dst_len == 0;

      forEachRtAttr(
          payload.subspan(sizeof(rtmsg)),
          [&](std::uint16_t type, std::span<const std::byte> attr) {
            if (type == RTA_DST) {
              entry.destination = formatIpBytes(info.rtm_family, attr);
            } else if (type == RTA_GATEWAY) {
              entry.gateway = formatIpBytes(info.rtm_family, attr);
            } else if (type == RTA_OIF && attr.size() == sizeof(std::uint32_t)) {
              std::uint32_t ifIndex = 0;
              std::memcpy(&ifIndex, attr.data(), sizeof(ifIndex));
              entry.ifIndex = ifIndex;
            } else if (type == RTA_PRIORITY && attr.size() == sizeof(std::uint32_t)) {
              std::uint32_t metric = 0;
              std::memcpy(&metric, attr.data(), sizeof(metric));
              entry.metric = metric;
            }
          }
      );

      if (entry.destination.empty() && entry.isDefault)
        entry.destination = entry.ipv6 ? "::" : "0.0.0.0";
      out.push_back(std::move(entry));
    });
  }

  void parseNetlinkNeighbours(std::span<const std::byte> buffer, std::vector<NeighbourEntry>& out) {
    forEachNlMsg(buffer, [&](const nlmsghdr& hdr, std::span<const std::byte> payload) {
      if (hdr.nlmsg_type != RTM_NEWNEIGH || payload.size() < sizeof(ndmsg))
        return;
      ndmsg info{};
      std::memcpy(&info, payload.data(), sizeof(info));
      if (info.ndm_family != AF_INET && info.ndm_family != AF_INET6)
        return;
      if (info.ndm_state == NUD_NONE || (info.ndm_state & NUD_NOARP) != 0)
        return;

      NeighbourEntry entry;
      entry.ifIndex = static_cast<std::uint32_t>(info.ndm_ifindex);
      entry.ipv6 = info.ndm_family == AF_INET6;
      entry.state = mapNeighbourState(info.ndm_state);
      entry.isRouter = (info.ndm_flags & NTF_ROUTER) != 0;

      forEachRtAttr(
          payload.subspan(sizeof(ndmsg)),
          [&](std::uint16_t type, std::span<const std::byte> attr) {
            if (type == NDA_DST)
              entry.ipAddress = formatIpBytes(info.ndm_family, attr);
            else if (type == NDA_LLADDR)
              entry.macAddress = formatMacBytes(attr);
          }
      );

      if (entry.ipAddress.empty())
        return;
      out.push_back(std::move(entry));
    });
  }

  NetworkSystemSnapshot readNetworkSystemSnapshot() {
    NetworkSystemSnapshot snapshot;
    const int fd = ::socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0) {
      snapshot.warnings.emplace_back(
          std::string("Failed to open NETLINK_ROUTE socket: ") + std::strerror(errno)
      );
      return snapshot;
    }

    timeval tv{};
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    (void)::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

    sockaddr_nl localAddr{};
    localAddr.nl_family = AF_NETLINK;
    if (::bind(fd, reinterpret_cast<sockaddr*>(&localAddr), sizeof(localAddr)) < 0) {
      snapshot.warnings.emplace_back(
          std::string("Failed to bind NETLINK_ROUTE socket: ") + std::strerror(errno)
      );
      ::close(fd);
      return snapshot;
    }

    std::vector<std::byte> buffer;
    std::string error;

    if (dumpNetlinkTable(fd, RTM_GETLINK, 1U, buffer, error))
      parseNetlinkLinks(buffer, snapshot.adapters);
    else
      snapshot.warnings.push_back("Netlink link dump failed: " + error);

    std::unordered_map<std::uint32_t, std::vector<SubnetPrefix>> addrByIf;
    if (dumpNetlinkTable(fd, RTM_GETADDR, 2U, buffer, error))
      parseNetlinkAddresses(buffer, addrByIf);
    else
      snapshot.warnings.push_back("Netlink address dump failed: " + error);

    if (dumpNetlinkTable(fd, RTM_GETROUTE, 3U, buffer, error))
      parseNetlinkRoutes(buffer, snapshot.routes);
    else
      snapshot.warnings.push_back("Netlink route dump failed: " + error);

    if (dumpNetlinkTable(fd, RTM_GETNEIGH, 4U, buffer, error))
      parseNetlinkNeighbours(buffer, snapshot.neighbours);
    else
      snapshot.warnings.push_back("Netlink neighbour dump failed: " + error);

    ::close(fd);

    std::unordered_map<std::uint32_t, std::size_t> adapterIndexByIf;
    for (std::size_t i = 0; i < snapshot.adapters.size(); ++i) {
      auto& adapter = snapshot.adapters[i];
      adapterIndexByIf[adapter.ifIndex] = i;

      if (auto it = addrByIf.find(adapter.ifIndex); it != addrByIf.end())
        adapter.subnets = std::move(it->second);

      std::error_code ec;
      const auto sysNet = std::filesystem::path("/sys/class/net") / adapter.name;
      const bool hasWireless = std::filesystem::exists(sysNet / "wireless", ec)
          || std::filesystem::exists(sysNet / "phy80211", ec);
      const bool sysfsVirtual = std::filesystem::exists(
          std::filesystem::path("/sys/devices/virtual/net") / adapter.name,
          ec
      );
      if (hasWireless || sysfsVirtual) {
        if (adapter.kind == AdapterKind::Ethernet || adapter.kind == AdapterKind::Unknown)
          adapter.kind =
              classifyAdapterKind(adapter.name, {}, adapter.isLoopback, hasWireless, sysfsVirtual);
        else if (hasWireless && adapter.kind != AdapterKind::Wireless)
          adapter.kind = AdapterKind::Wireless;
        adapter.isVirtual = adapter.isVirtual || sysfsVirtual;
        adapter.displayLabel = buildAdapterDisplayLabel(adapter);
      }
    }

    for (auto& route : snapshot.routes) {
      if (auto it = adapterIndexByIf.find(route.ifIndex); it != adapterIndexByIf.end()) {
        auto& adapter = snapshot.adapters[it->second];
        route.adapterName = adapter.name;
        if (route.isDefault && !route.gateway.empty()) {
          if (std::ranges::find(adapter.gatewayAddresses, route.gateway)
              == adapter.gatewayAddresses.end())
            adapter.gatewayAddresses.push_back(route.gateway);
        }
      }
    }

    for (auto& neigh : snapshot.neighbours) {
      if (auto it = adapterIndexByIf.find(neigh.ifIndex); it != adapterIndexByIf.end())
        neigh.adapterName = snapshot.adapters[it->second].name;
    }

    return snapshot;
  }

  std::vector<DiscoveryObservation>
  observationsFromSystemSnapshot(const NetworkSystemSnapshot& system) {
    std::vector<DiscoveryObservation> observations;

    std::unordered_set<std::string> loopbackIfs;
    for (const auto& adapter : system.adapters) {
      if (adapter.isLoopback)
        loopbackIfs.insert(adapter.name);
    }

    for (const auto& route : system.routes) {
      if (!route.isDefault || route.gateway.empty())
        continue;
      if (isLinkLocalOrMulticastIp(route.gateway, route.ipv6))
        continue;
      if (!route.adapterName.empty() && loopbackIfs.contains(route.adapterName))
        continue;

      DiscoveryObservation obs;
      obs.source = DiscoverySource::Routing;
      if (route.ipv6)
        obs.ipv6Addresses.push_back(route.gateway);
      else
        obs.ipv4Addresses.push_back(route.gateway);
      if (!route.adapterName.empty())
        obs.adapters.push_back(route.adapterName);
      obs.isGateway = true;
      obs.activeReachability = true;
      obs.infrastructureHint = InfrastructureHint::Router;
      observations.push_back(std::move(obs));
    }

    for (const auto& neigh : system.neighbours) {
      if (neigh.ipAddress.empty() || isLinkLocalOrMulticastIp(neigh.ipAddress, neigh.ipv6))
        continue;
      if (!neigh.adapterName.empty() && loopbackIfs.contains(neigh.adapterName))
        continue;

      const bool reachable = neigh.state == NeighbourState::Reachable
          || neigh.state == NeighbourState::Permanent
          || neigh.state == NeighbourState::Delay
          || neigh.state == NeighbourState::Probe;

      DiscoveryObservation obs;
      obs.source = DiscoverySource::Neighbour;
      if (neigh.ipv6)
        obs.ipv6Addresses.push_back(neigh.ipAddress);
      else
        obs.ipv4Addresses.push_back(neigh.ipAddress);
      if (!neigh.macAddress.empty())
        obs.macAddresses.push_back(neigh.macAddress);
      if (!neigh.adapterName.empty())
        obs.adapters.push_back(neigh.adapterName);
      obs.isGateway = neigh.isRouter;
      obs.activeReachability = reachable;
      obs.infrastructureHint =
          neigh.isRouter ? InfrastructureHint::Router : InfrastructureHint::None;
      observations.push_back(std::move(obs));
    }

    return observations;
  }

} // namespace net::discovery
