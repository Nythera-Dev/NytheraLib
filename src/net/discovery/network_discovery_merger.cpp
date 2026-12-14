#include "net/discovery/network_discovery_merger.h"

#include "net/discovery/network_interfaces.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <ranges>

namespace net::discovery {
  namespace {

    template <typename T> void appendUniqueSorted(std::vector<T>& target, const T& value) {
      if (std::ranges::find(target, value) == target.end()) {
        target.push_back(value);
        std::ranges::sort(target);
      }
    }

    template <typename T>
    void mergeUniqueSorted(std::vector<T>& target, const std::vector<T>& source) {
      for (const auto& item : source) {
        if (std::ranges::find(target, item) == target.end())
          target.push_back(item);
      }
      std::ranges::sort(target);
    }

    void mergeUniqueDestinations(
        std::vector<FilesystemDestination>& target,
        const std::vector<FilesystemDestination>& source
    ) {
      for (const auto& item : source) {
        if (std::ranges::find(target, item) == target.end())
          target.push_back(item);
      }
      std::ranges::sort(target, [](const FilesystemDestination& a, const FilesystemDestination& b) {
        if (a.protocol != b.protocol)
          return static_cast<std::uint8_t>(a.protocol) < static_cast<std::uint8_t>(b.protocol);
        if (a.label != b.label)
          return a.label < b.label;
        if (a.uri != b.uri)
          return a.uri < b.uri;
        return a.mountedPath < b.mountedPath;
      });
    }

    bool sharesAny(const std::vector<std::string>& a, const std::vector<std::string>& b) {
      for (const auto& item : a) {
        if (std::ranges::find(b, item) != b.end())
          return true;
      }
      return false;
    }

    int infrastructureRank(InfrastructureHint hint) noexcept {
      switch (hint) {
      case InfrastructureHint::None:
        return 0;
      case InfrastructureHint::Router:
        return 1;
      case InfrastructureHint::Switch:
        return 2;
      case InfrastructureHint::Modem:
        return 3;
      }
      return 0;
    }

    bool isValidHttpUrl(std::string_view url) {
      return url.starts_with("http://") || url.starts_with("https://");
    }

    std::string asciiLower(std::string_view text) {
      std::string out;
      out.reserve(text.size());
      for (const char ch : text)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
      return out;
    }

    bool hasPort(const std::vector<std::uint16_t>& ports, std::uint16_t port) {
      return std::ranges::find(ports, port) != ports.end();
    }

    bool hasServicePrefix(const std::vector<std::string>& services, std::string_view needle) {
      const std::string lowerNeedle = asciiLower(needle);
      for (const auto& svc : services) {
        if (asciiLower(svc).contains(lowerNeedle))
          return true;
      }
      return false;
    }

  } // namespace

  void NetworkDiscoveryMerger::reset(std::vector<AdapterInfo> adapters) {
    m_adapters = std::move(adapters);
    m_devices.clear();
    m_passiveEnrichments.clear();
    ++m_generation;
  }

  void NetworkDiscoveryMerger::setAdapters(std::vector<AdapterInfo> adapters) {
    m_adapters = std::move(adapters);
    ++m_generation;
  }

  NetworkDiscoveryMerger::DeviceRecord
  NetworkDiscoveryMerger::normalizeObservation(const DiscoveryObservation& observation) {
    DeviceRecord rec;
    rec.explicitDisplayName = observation.displayName;
    rec.isGateway = observation.isGateway;
    rec.infrastructureHint = observation.infrastructureHint;
    rec.sourcesMask = static_cast<std::uint32_t>(observation.source);

    if (observation.explicitManagementUrl && isValidHttpUrl(*observation.explicitManagementUrl))
      rec.explicitManagementUrl = *observation.explicitManagementUrl;

    for (const auto& host : observation.hostnames) {
      const std::string norm = normalizeHostname(host);
      if (!norm.empty())
        appendUniqueSorted(rec.hostnames, norm);
    }

    for (const auto& ip : observation.ipv4Addresses) {
      bool isV6 = false;
      const std::string norm = normalizeIpAddress(ip, &isV6);
      if (!norm.empty()) {
        if (isV6)
          appendUniqueSorted(rec.ipv6Addresses, norm);
        else
          appendUniqueSorted(rec.ipv4Addresses, norm);
      }
    }

    for (const auto& ip : observation.ipv6Addresses) {
      bool isV6 = false;
      const std::string norm = normalizeIpAddress(ip, &isV6);
      if (!norm.empty()) {
        if (isV6)
          appendUniqueSorted(rec.ipv6Addresses, norm);
        else
          appendUniqueSorted(rec.ipv4Addresses, norm);
      }
    }

    for (const auto& mac : observation.macAddresses) {
      const std::string norm = normalizeMacAddress(mac);
      if (!norm.empty())
        appendUniqueSorted(rec.macAddresses, norm);
    }

    for (const auto& adapter : observation.adapters) {
      if (!adapter.empty())
        appendUniqueSorted(rec.adapters, adapter);
    }

    for (const auto port : observation.openPorts) {
      if (port != 0)
        appendUniqueSorted(rec.openPorts, port);
    }

    for (const auto& svc : observation.avahiServices) {
      if (!svc.empty())
        appendUniqueSorted(rec.avahiServices, svc);
    }

    for (const auto& note : observation.metadataNotes) {
      if (!note.empty())
        appendUniqueSorted(rec.metadataNotes, note);
    }

    mergeUniqueDestinations(rec.destinations, observation.destinations);
    return rec;
  }

  bool NetworkDiscoveryMerger::recordsShareIdentity(const DeviceRecord& a, const DeviceRecord& b) {
    return sharesAny(a.ipv4Addresses, b.ipv4Addresses)
        || sharesAny(a.ipv6Addresses, b.ipv6Addresses)
        || sharesAny(a.macAddresses, b.macAddresses)
        || sharesAny(a.hostnames, b.hostnames);
  }

  bool NetworkDiscoveryMerger::passiveMatchesActive(
      const DeviceRecord& active,
      const DeviceRecord& passive
  ) {
    return sharesAny(active.ipv4Addresses, passive.ipv4Addresses)
        || sharesAny(active.ipv6Addresses, passive.ipv6Addresses)
        || sharesAny(active.macAddresses, passive.macAddresses);
  }

  void NetworkDiscoveryMerger::mergeRecordInto(DeviceRecord& target, DeviceRecord&& source) {
    if (target.explicitDisplayName.empty() && !source.explicitDisplayName.empty())
      target.explicitDisplayName = std::move(source.explicitDisplayName);
    mergeUniqueSorted(target.hostnames, source.hostnames);
    mergeUniqueSorted(target.ipv4Addresses, source.ipv4Addresses);
    mergeUniqueSorted(target.ipv6Addresses, source.ipv6Addresses);
    mergeUniqueSorted(target.macAddresses, source.macAddresses);
    mergeUniqueSorted(target.adapters, source.adapters);
    mergeUniqueSorted(target.openPorts, source.openPorts);
    mergeUniqueSorted(target.avahiServices, source.avahiServices);
    mergeUniqueSorted(target.metadataNotes, source.metadataNotes);
    mergeUniqueDestinations(target.destinations, source.destinations);
    target.isGateway = target.isGateway || source.isGateway;
    if (infrastructureRank(source.infrastructureHint)
        > infrastructureRank(target.infrastructureHint))
      target.infrastructureHint = source.infrastructureHint;
    if (!target.explicitManagementUrl && source.explicitManagementUrl)
      target.explicitManagementUrl = std::move(source.explicitManagementUrl);
    target.sourcesMask |= source.sourcesMask;
  }

  void
  NetworkDiscoveryMerger::applyPassiveToRecord(DeviceRecord& target, const DeviceRecord& passive) {
    mergeUniqueSorted(target.macAddresses, passive.macAddresses);
    mergeUniqueSorted(target.adapters, passive.adapters);
    target.isGateway = target.isGateway || passive.isGateway;
    if (infrastructureRank(passive.infrastructureHint)
        > infrastructureRank(target.infrastructureHint))
      target.infrastructureHint = passive.infrastructureHint;
    target.sourcesMask |= passive.sourcesMask;
  }

  void NetworkDiscoveryMerger::addObservation(const DiscoveryObservation& observation) {
    DeviceRecord incoming = normalizeObservation(observation);
    if (incoming.ipv4Addresses.empty()
        && incoming.ipv6Addresses.empty()
        && incoming.macAddresses.empty()
        && incoming.hostnames.empty()) {
      return;
    }

    if (!observation.activeReachability) {
      bool applied = false;
      for (auto& existing : m_devices) {
        if (passiveMatchesActive(existing, incoming)) {
          applyPassiveToRecord(existing, incoming);
          applied = true;
        }
      }
      if (!applied)
        m_passiveEnrichments.push_back(std::move(incoming));
      else
        ++m_generation;
      return;
    }

    std::vector<std::size_t> matchedIndices;
    for (std::size_t i = 0; i < m_devices.size(); ++i) {
      if (recordsShareIdentity(m_devices[i], incoming))
        matchedIndices.push_back(i);
    }

    std::size_t primaryIndex = 0;
    if (matchedIndices.empty()) {
      m_devices.push_back(std::move(incoming));
      primaryIndex = m_devices.size() - 1U;
    } else {
      primaryIndex = matchedIndices.front();
      mergeRecordInto(m_devices[primaryIndex], std::move(incoming));
      for (std::size_t i = matchedIndices.size(); i-- > 1U;) {
        const std::size_t idx = matchedIndices[i];
        mergeRecordInto(m_devices[primaryIndex], std::move(m_devices[idx]));
        m_devices.erase(m_devices.begin() + static_cast<std::ptrdiff_t>(idx));
      }
    }

    for (const auto& passive : m_passiveEnrichments) {
      if (passiveMatchesActive(m_devices[primaryIndex], passive))
        applyPassiveToRecord(m_devices[primaryIndex], passive);
    }
    ++m_generation;
  }

  void NetworkDiscoveryMerger::addObservations(std::span<const DiscoveryObservation> observations) {
    for (const auto& obs : observations)
      addObservation(obs);
  }

  DeviceKind NetworkDiscoveryMerger::classifyDevice(const DeviceRecord& record) {
    if (record.infrastructureHint == InfrastructureHint::Modem)
      return DeviceKind::Modem;
    if (record.infrastructureHint == InfrastructureHint::Switch)
      return DeviceKind::Switch;
    if (record.isGateway || record.infrastructureHint == InfrastructureHint::Router)
      return DeviceKind::Router;

    if (!record.destinations.empty()
        || hasPort(record.openPorts, 445)
        || hasPort(record.openPorts, 139)
        || hasPort(record.openPorts, 2049)
        || hasServicePrefix(record.avahiServices, "_smb._tcp")
        || hasServicePrefix(record.avahiServices, "_nfs._tcp")) {
      return DeviceKind::FileServer;
    }

    if (hasServicePrefix(record.avahiServices, "_ipp._tcp")
        || hasServicePrefix(record.avahiServices, "_ipps._tcp")
        || hasServicePrefix(record.avahiServices, "_printer._tcp")) {
      return DeviceKind::Printer;
    }

    if (hasServicePrefix(record.avahiServices, "_googlecast._tcp")
        || hasServicePrefix(record.avahiServices, "_airplay._tcp")
        || hasServicePrefix(record.avahiServices, "_raop._tcp")
        || hasServicePrefix(record.avahiServices, "_roku-rcp._tcp")) {
      return DeviceKind::MediaDevice;
    }

    if (hasSource(record.sourcesMask, DiscoverySource::WsDiscovery)
        || hasServicePrefix(record.avahiServices, "_workstation._tcp")) {
      return DeviceKind::Workstation;
    }

    return DeviceKind::Unknown;
  }

  std::optional<std::string>
  NetworkDiscoveryMerger::resolveManagementUrl(const DeviceRecord& record, DeviceKind kind) {
    if (kind != DeviceKind::Router && kind != DeviceKind::Switch && kind != DeviceKind::Modem)
      return std::nullopt;

    if (record.explicitManagementUrl)
      return record.explicitManagementUrl;

    std::string host;
    if (!record.ipv4Addresses.empty())
      host = record.ipv4Addresses.front();
    else if (!record.ipv6Addresses.empty())
      host = "[" + record.ipv6Addresses.front() + "]";
    else
      return std::nullopt;

    if (hasPort(record.openPorts, 443))
      return "https://" + host;
    if (hasPort(record.openPorts, 8443))
      return "https://" + host + ":8443";
    if (hasPort(record.openPorts, 80))
      return "http://" + host;
    if (hasPort(record.openPorts, 8080))
      return "http://" + host + ":8080";
    return std::nullopt;
  }

  std::string NetworkDiscoveryMerger::computeStableId(const DeviceRecord& record) {
    if (!record.macAddresses.empty())
      return "mac:" + record.macAddresses.front();
    if (!record.ipv4Addresses.empty())
      return "ip4:" + record.ipv4Addresses.front();
    if (!record.ipv6Addresses.empty())
      return "ip6:" + record.ipv6Addresses.front();
    if (!record.hostnames.empty())
      return "host:" + record.hostnames.front();
    return "unknown";
  }

  std::string NetworkDiscoveryMerger::computeDisplayName(const DeviceRecord& record) {
    if (!record.explicitDisplayName.empty())
      return record.explicitDisplayName;
    if (!record.hostnames.empty())
      return record.hostnames.front();
    if (!record.ipv4Addresses.empty())
      return record.ipv4Addresses.front();
    if (!record.ipv6Addresses.empty())
      return record.ipv6Addresses.front();
    if (!record.macAddresses.empty())
      return record.macAddresses.front();
    return "Unknown device";
  }

  NetworkDiscoverySnapshot NetworkDiscoveryMerger::buildSnapshot(
      bool scanning,
      bool nmapAvailable,
      bool avahiAvailable,
      std::vector<std::string> warnings
  ) const {
    NetworkDiscoverySnapshot snapshot;
    snapshot.adapters = m_adapters;
    snapshot.scanning = scanning;
    snapshot.nmapAvailable = nmapAvailable;
    snapshot.avahiAvailable = avahiAvailable;
    snapshot.warnings = std::move(warnings);
    snapshot.generation = m_generation;
    snapshot.devices.reserve(m_devices.size());

    for (const auto& rec : m_devices) {
      DiscoveredDevice device;
      device.id = computeStableId(rec);
      device.displayName = computeDisplayName(rec);
      device.hostnames = rec.hostnames;
      device.ipv4Addresses = rec.ipv4Addresses;
      device.ipv6Addresses = rec.ipv6Addresses;
      device.macAddresses = rec.macAddresses;
      device.adapters = rec.adapters;
      device.openPorts = rec.openPorts;
      device.avahiServices = rec.avahiServices;
      device.metadataNotes = rec.metadataNotes;
      device.destinations = rec.destinations;
      device.isGateway = rec.isGateway;
      device.kind = classifyDevice(rec);
      device.managementUrl = resolveManagementUrl(rec, device.kind);
      device.sourcesMask = rec.sourcesMask;
      snapshot.devices.push_back(std::move(device));
    }

    std::ranges::sort(snapshot.devices, [](const DiscoveredDevice& a, const DiscoveredDevice& b) {
      if (a.isGateway != b.isGateway)
        return a.isGateway > b.isGateway;
      if (a.displayName != b.displayName)
        return a.displayName < b.displayName;
      return a.id < b.id;
    });

    return snapshot;
  }

} // namespace net::discovery
