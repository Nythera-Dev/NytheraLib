// Adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
#include "net/discovery/ws_discovery.h"

#include "net/discovery/network_interfaces.h"
#include "net/discovery/ws_discovery_metadata.h"
#include "net/discovery/ws_discovery_protocol.h"

#include <algorithm>
#include <arpa/inet.h>
#include <array>
#include <cstring>
#include <future>
#include <gio/gio.h>
#include <ifaddrs.h>
#include <map>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <set>
#include <sys/socket.h>
#include <utility>

namespace net::discovery {
  namespace {

    constexpr std::size_t kMaxServers = 512;
    constexpr std::size_t kMaxSockets = 64;
    constexpr std::size_t kMaxMetadataJobs = 4;

    template <typename T> struct GObjDeleter {
      void operator()(T* ptr) const noexcept {
        if (ptr != nullptr)
          g_object_unref(ptr);
      }
    };
    template <typename T> using GObjPtr = std::unique_ptr<T, GObjDeleter<T>>;

    struct Interface {
      std::string name;
      unsigned index = 0;
      int family = AF_UNSPEC;
      std::array<unsigned char, 16> address{};
      std::array<unsigned char, 16> mask{};
    };

    struct Socket {
      GObjPtr<GSocket> socket;
      Interface interface;
      GObjPtr<GSocketAddress> group;
    };

    struct PendingMetadata {
      std::string endpoint;
      wsd::Peer peer;
      std::string adapterName;
      wsd::MetadataTarget target;
      bool modern = false;
    };

    std::string uuidUrn() {
      gchar* raw = g_uuid_string_random();
      std::string out = "urn:uuid:";
      if (raw != nullptr) {
        out += raw;
        g_free(raw);
      }
      return out;
    }

    std::vector<Interface> listMulticastInterfaces() {
      std::vector<Interface> result;
      ifaddrs* raw = nullptr;
      if (getifaddrs(&raw) != 0)
        return result;
      const std::unique_ptr<ifaddrs, decltype(&freeifaddrs)> owned(raw, freeifaddrs);
      std::set<std::pair<unsigned, int>> added;
      for (auto* it = raw; it && result.size() < kMaxSockets / 2; it = it->ifa_next) {
        if (!it->ifa_addr
            || !it->ifa_netmask
            || !(it->ifa_flags & IFF_UP)
            || !(it->ifa_flags & IFF_MULTICAST)
            || (it->ifa_flags & IFF_LOOPBACK)) {
          continue;
        }
        const int family = it->ifa_addr->sa_family;
        if (family != AF_INET && family != AF_INET6)
          continue;
        const unsigned index = if_nametoindex(it->ifa_name);
        if (index == 0 || added.contains({index, family}))
          continue;
        Interface entry{.name = it->ifa_name, .index = index, .family = family};
        if (family == AF_INET) {
          std::memcpy(
              entry.address.data(),
              &reinterpret_cast<sockaddr_in*>(it->ifa_addr)->sin_addr,
              4
          );
          std::memcpy(
              entry.mask.data(),
              &reinterpret_cast<sockaddr_in*>(it->ifa_netmask)->sin_addr,
              4
          );
        } else {
          const auto* address = reinterpret_cast<sockaddr_in6*>(it->ifa_addr);
          if (!IN6_IS_ADDR_LINKLOCAL(&address->sin6_addr))
            continue;
          std::memcpy(entry.address.data(), &address->sin6_addr, 16);
          std::memcpy(
              entry.mask.data(),
              &reinterpret_cast<sockaddr_in6*>(it->ifa_netmask)->sin6_addr,
              16
          );
        }
        added.emplace(index, family);
        result.push_back(std::move(entry));
      }
      return result;
    }

    std::optional<Socket> openSocket(const Interface& interface) {
      const auto family = interface.family == AF_INET ? G_SOCKET_FAMILY_IPV4 : G_SOCKET_FAMILY_IPV6;
      GObjPtr<GSocket> sock(
          g_socket_new(family, G_SOCKET_TYPE_DATAGRAM, G_SOCKET_PROTOCOL_UDP, nullptr)
      );
      if (!sock)
        return std::nullopt;
      g_socket_set_blocking(sock.get(), FALSE);
      g_socket_set_multicast_ttl(sock.get(), 1);
      const GObjPtr<GInetAddress> local(
          g_inet_address_new_from_bytes(interface.address.data(), family)
      );
      GObjPtr<GSocketAddress> bindAddr;
      if (family == G_SOCKET_FAMILY_IPV6) {
        bindAddr.reset(G_SOCKET_ADDRESS(g_object_new(
            G_TYPE_INET_SOCKET_ADDRESS,
            "address",
            local.get(),
            "port",
            0,
            "scope-id",
            interface.index,
            nullptr
        )));
        if (!g_socket_set_option(sock.get(), IPPROTO_IPV6, IPV6_V6ONLY, 1, nullptr)
            || !g_socket_set_option(
                sock.get(),
                IPPROTO_IPV6,
                IPV6_MULTICAST_IF,
                static_cast<int>(interface.index),
                nullptr
            )) {
          return std::nullopt;
        }
      } else {
        bindAddr.reset(g_inet_socket_address_new(local.get(), 0));
        ip_mreqn route{};
        route.imr_ifindex = static_cast<int>(interface.index);
        if (setsockopt(
                g_socket_get_fd(sock.get()),
                IPPROTO_IP,
                IP_MULTICAST_IF,
                &route,
                sizeof(route)
            )
            != 0)
          return std::nullopt;
        (void)g_socket_set_option(sock.get(), IPPROTO_IP, IP_MULTICAST_LOOP, 0, nullptr);
      }
      if (!g_socket_bind(sock.get(), bindAddr.get(), TRUE, nullptr))
        return std::nullopt;

      const GObjPtr<GInetAddress> mcastAddr(g_inet_address_new_from_string(
          family == G_SOCKET_FAMILY_IPV4 ? "239.255.255.250" : "ff02::c"
      ));
      GObjPtr<GSocketAddress> group(g_inet_socket_address_new(mcastAddr.get(), 3702));
      return Socket{.socket = std::move(sock), .interface = interface, .group = std::move(group)};
    }

    std::optional<wsd::Peer> peerFromAddress(GSocketAddress* address) {
      if (!G_IS_INET_SOCKET_ADDRESS(address))
        return std::nullopt;
      auto* inet = G_INET_SOCKET_ADDRESS(address);
      gchar* rawText = g_inet_address_to_string(g_inet_socket_address_get_address(inet));
      if (!rawText)
        return std::nullopt;
      std::string text(rawText);
      g_free(rawText);
      const std::uint32_t scope = g_inet_socket_address_get_scope_id(inet);
      return wsd::Peer{.address = std::move(text), .scope = scope};
    }

    std::string adapterNameForScope(std::uint32_t scope, const std::string& fallback) {
      if (scope != 0) {
        char buf[IF_NAMESIZE]{};
        if (if_indextoname(scope, buf) != nullptr)
          return std::string(buf);
      }
      return fallback;
    }

    DiscoveryObservation buildObservation(
        const wsd::Peer& peer,
        const std::string& adapterName,
        const std::string& friendlyName
    ) {
      DiscoveryObservation obs;
      obs.source = DiscoverySource::WsDiscovery;
      bool isV6 = false;
      const std::string normIp = normalizeIpAddress(peer.address, &isV6);
      if (normIp.empty())
        return obs;
      if (isV6)
        obs.ipv6Addresses.push_back(normIp);
      else
        obs.ipv4Addresses.push_back(normIp);

      if (!adapterName.empty())
        obs.adapters.push_back(adapterName);

      if (!friendlyName.empty()) {
        obs.displayName = friendlyName;
        const std::string normHost = normalizeHostname(friendlyName);
        if (!normHost.empty())
          obs.hostnames.push_back(normHost);
      }

      const std::string label = !friendlyName.empty() ? friendlyName : normIp;
      obs.destinations.push_back(
          FilesystemDestination{
              .protocol = FilesystemProtocol::Smb,
              .label = label,
              .uri = wsd::smbUri(peer),
              .mountedPath = {},
          }
      );
      obs.activeReachability = true;
      return obs;
    }

    void sendProbes(const std::vector<Socket>& sockets, std::set<std::string>& sentIds) {
      for (const bool modern : {true, false}) {
        const std::string id = uuidUrn();
        sentIds.insert(id);
        const std::string payload = wsd::probe(id, modern);
        for (const auto& sock : sockets) {
          (void)g_socket_send_to(
              sock.socket.get(),
              sock.group.get(),
              payload.data(),
              payload.size(),
              nullptr,
              nullptr
          );
        }
      }
    }

  } // namespace

  WsDiscoveryResult runWsDiscovery(
      const std::atomic<bool>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation,
      WsDiscoveryOptions options
  ) {
    WsDiscoveryResult result;
    const auto ifaces = listMulticastInterfaces();
    std::vector<Socket> sockets;
    for (const auto& iface : ifaces) {
      if (auto sock = openSocket(iface))
        sockets.push_back(std::move(*sock));
    }
    if (sockets.empty())
      return result;

    std::set<std::string> sentIds;
    sendProbes(sockets, sentIds);

    const auto start = std::chrono::steady_clock::now();
    const auto secondBurstAt = start + std::chrono::milliseconds(300);
    const auto deadline = start + options.listenWindow;
    bool sentSecondBurst = false;

    std::map<std::string, wsd::Peer> seenEndpoints;
    std::set<std::string> seenPeers;
    std::vector<PendingMetadata> pendingMetadata;
    std::set<std::string> requestedMetadataUris;
    std::array<char, wsd::kPacketLimit> buffer{};

    while (!cancel.load(std::memory_order_relaxed)) {
      const auto now = std::chrono::steady_clock::now();
      if (now >= deadline)
        break;
      if (!sentSecondBurst && now >= secondBurstAt) {
        sendProbes(sockets, sentIds);
        sentSecondBurst = true;
      }

      std::vector<pollfd> pfds;
      pfds.reserve(sockets.size());
      for (const auto& s : sockets)
        pfds.push_back(
            pollfd{.fd = g_socket_get_fd(s.socket.get()), .events = POLLIN, .revents = 0}
        );

      const auto remainingMs =
          std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
      const int waitMs = static_cast<int>(std::clamp<long long>(remainingMs, 1, 50));
      const int ready = ::poll(pfds.data(), static_cast<nfds_t>(pfds.size()), waitMs);
      if (ready <= 0)
        continue;

      for (std::size_t i = 0; i < sockets.size(); ++i) {
        if ((pfds[i].revents & POLLIN) == 0)
          continue;
        for (int packetCount = 0; packetCount < 32; ++packetCount) {
          GSocketAddress* rawSender = nullptr;
          const gssize received = g_socket_receive_from(
              sockets[i].socket.get(),
              &rawSender,
              buffer.data(),
              buffer.size(),
              nullptr,
              nullptr
          );
          const GObjPtr<GSocketAddress> sender(rawSender);
          if (received <= 0 || !sender)
            break;

          const auto peer = peerFromAddress(sender.get());
          if (!peer)
            continue;

          const std::string_view xml(buffer.data(), static_cast<std::size_t>(received));
          for (const auto& message : wsd::parse(xml)) {
            if (message.kind == wsd::Kind::Bye
                || !message.computer
                || seenEndpoints.size() >= kMaxServers)
              continue;
            if ((message.kind == wsd::Kind::Match || message.kind == wsd::Kind::Resolve)
                && !message.relatesTo.empty()
                && !sentIds.contains(message.relatesTo)) {
              continue;
            }

            const std::string adapterName =
                adapterNameForScope(peer->scope, sockets[i].interface.name);
            const std::string peerKey = peer->address + "|" + adapterName;
            seenEndpoints.try_emplace(message.endpoint, *peer);

            if (seenPeers.insert(peerKey).second) {
              auto obs = buildObservation(*peer, adapterName, {});
              if (!obs.ipv4Addresses.empty() || !obs.ipv6Addresses.empty()) {
                if (onObservation)
                  onObservation(obs);
                result.observations.push_back(std::move(obs));
              }
            }

            if (options.fetchMetadata && pendingMetadata.size() < kMaxServers) {
              for (const auto& xaddr : message.addresses) {
                if (auto target = wsd::metadataTarget(xaddr, *peer)) {
                  if (requestedMetadataUris.insert(target->uri).second) {
                    pendingMetadata.push_back(
                        PendingMetadata{
                            .endpoint = message.endpoint,
                            .peer = *peer,
                            .adapterName = adapterName,
                            .target = std::move(*target),
                            .modern = message.modern,
                        }
                    );
                    break;
                  }
                }
              }
            }
          }
        }
      }
    }

    if (options.fetchMetadata
        && !pendingMetadata.empty()
        && !cancel.load(std::memory_order_relaxed)) {
      std::size_t nextIdx = 0;
      while (nextIdx < pendingMetadata.size() && !cancel.load(std::memory_order_relaxed)) {
        const std::size_t batchEnd = std::min(pendingMetadata.size(), nextIdx + kMaxMetadataJobs);
        std::vector<std::future<std::pair<std::size_t, std::string>>> futures;
        futures.reserve(batchEnd - nextIdx);
        for (std::size_t idx = nextIdx; idx < batchEnd; ++idx) {
          futures.push_back(std::async(std::launch::async, [&pendingMetadata, idx, &cancel] {
            const auto& req = pendingMetadata[idx];
            return std::pair{
                idx,
                wsd::fetchMetadataName(req.target, req.endpoint, req.modern, cancel)
            };
          }));
        }
        for (auto& fut : futures) {
          auto [idx, friendlyName] = fut.get();
          if (friendlyName.empty())
            continue;
          const auto& req = pendingMetadata[idx];
          auto obs = buildObservation(req.peer, req.adapterName, friendlyName);
          if (!obs.ipv4Addresses.empty() || !obs.ipv6Addresses.empty()) {
            if (onObservation)
              onObservation(obs);
            result.observations.push_back(std::move(obs));
          }
        }
        nextIdx = batchEnd;
      }
    }

    return result;
  }

} // namespace net::discovery
