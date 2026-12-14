#include "net/discovery/nmap_discovery.h"

#include "core/process/process.h"
#include "net/discovery/network_interfaces.h"

#include <algorithm>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <memory>
#include <unordered_set>

namespace net::discovery {
  namespace {

    using Document = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;

    std::string xmlText(const xmlChar* raw) {
      return raw ? reinterpret_cast<const char*>(raw) : "";
    }

    std::string xmlProp(xmlNode* node, const char* name) {
      xmlChar* raw = xmlGetProp(node, reinterpret_cast<const xmlChar*>(name));
      std::string out = xmlText(raw);
      xmlFree(raw);
      return out;
    }

    bool boundedXml(const xmlNode* node, unsigned depth, std::size_t& count) {
      for (; node; node = node->next) {
        if (++count > 65536 || depth > 32 || !boundedXml(node->children, depth + 1, count))
          return false;
      }
      return true;
    }

    bool hasAllowedNmapDoctype(const xmlDoc* doc) {
      if (doc == nullptr || doc->extSubset != nullptr)
        return false;
      if (doc->intSubset == nullptr)
        return true;
      return xmlText(doc->intSubset->name) == "nmaprun"
          && doc->intSubset->ExternalID == nullptr
          && doc->intSubset->SystemID == nullptr
          && doc->intSubset->children == nullptr
          && doc->intSubset->entities == nullptr
          && doc->intSubset->pentities == nullptr
          && doc->intSubset->notations == nullptr;
    }

  } // namespace

  bool isNmapAvailable() { return process::commandExists("nmap"); }

  std::vector<NmapScanTarget> collectNmapScanTargets(const std::vector<AdapterInfo>& adapters) {
    std::vector<NmapScanTarget> targets;
    std::unordered_set<std::string> seenCidrs;
    for (const auto& adapter : adapters) {
      if (!adapter.isUp || !adapter.isRunning || adapter.isLoopback || adapter.isVirtual)
        continue;
      for (const auto& subnet : adapter.subnets) {
        if (subnet.ipv6)
          continue;
        const auto cidr = computeNmapScanCidr(subnet.address, subnet.prefixLength);
        if (!cidr || !seenCidrs.insert(*cidr).second)
          continue;
        targets.push_back(NmapScanTarget{.adapterName = adapter.name, .cidr = *cidr});
      }
    }
    return targets;
  }

  std::vector<DiscoveryObservation>
  parseNmapHostDiscoveryXml(std::string_view xml, std::string_view adapterName) {
    std::vector<DiscoveryObservation> observations;
    if (xml.empty() || xml.size() > 8U * 1024U * 1024U || xml.contains('\0'))
      return observations;

    Document doc(
        xmlReadMemory(
            xml.data(),
            static_cast<int>(xml.size()),
            nullptr,
            nullptr,
            XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING
        ),
        xmlFreeDoc
    );
    std::size_t nodeCount = 0;
    if (!doc
        || !hasAllowedNmapDoctype(doc.get())
        || !boundedXml(xmlDocGetRootElement(doc.get()), 0, nodeCount)) {
      return observations;
    }

    xmlNode* root = xmlDocGetRootElement(doc.get());
    if (root == nullptr || xmlText(root->name) != "nmaprun")
      return observations;

    for (xmlNode* child = root->children; child != nullptr; child = child->next) {
      if (child->type != XML_ELEMENT_NODE || xmlText(child->name) != "host")
        continue;

      bool isUp = false;
      DiscoveryObservation obs;
      obs.source = DiscoverySource::Nmap;
      obs.activeReachability = true;
      if (!adapterName.empty())
        obs.adapters.emplace_back(adapterName);

      for (xmlNode* hChild = child->children; hChild != nullptr; hChild = hChild->next) {
        if (hChild->type != XML_ELEMENT_NODE)
          continue;
        const std::string name = xmlText(hChild->name);
        if (name == "status") {
          if (xmlProp(hChild, "state") == "up")
            isUp = true;
        } else if (name == "address") {
          const std::string addr = xmlProp(hChild, "addr");
          const std::string addrType = xmlProp(hChild, "addrtype");
          if (addrType == "ipv4") {
            const std::string norm = normalizeIpAddress(addr);
            if (!norm.empty())
              obs.ipv4Addresses.push_back(norm);
          } else if (addrType == "ipv6") {
            const std::string norm = normalizeIpAddress(addr);
            if (!norm.empty())
              obs.ipv6Addresses.push_back(norm);
          } else if (addrType == "mac") {
            const std::string norm = normalizeMacAddress(addr);
            if (!norm.empty())
              obs.macAddresses.push_back(norm);
          }
        } else if (name == "hostnames") {
          for (xmlNode* hn = hChild->children; hn != nullptr; hn = hn->next) {
            if (hn->type != XML_ELEMENT_NODE || xmlText(hn->name) != "hostname")
              continue;
            const std::string host = xmlProp(hn, "name");
            const std::string norm = normalizeHostname(host);
            if (!norm.empty() && std::ranges::find(obs.hostnames, norm) == obs.hostnames.end())
              obs.hostnames.push_back(norm);
          }
        }
      }

      if (isUp && (!obs.ipv4Addresses.empty() || !obs.ipv6Addresses.empty()))
        observations.push_back(std::move(obs));
    }

    return observations;
  }

  NmapDiscoveryResult runNmapHostDiscovery(
      const std::vector<AdapterInfo>& adapters,
      const std::shared_ptr<std::atomic<bool>>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation,
      std::chrono::milliseconds timeoutPerTarget
  ) {
    NmapDiscoveryResult result;
    result.available = isNmapAvailable();
    if (!result.available)
      return result;

    const auto targets = collectNmapScanTargets(adapters);
    for (const auto& target : targets) {
      if (cancel && cancel->load(std::memory_order_relaxed))
        break;

      process::RunOptions opts;
      opts.timeout = timeoutPerTarget;
      opts.maxOutputBytes = 4U * 1024U * 1024U;
      opts.cancel = cancel;

      // General host discovery only (-sn): never perform port scanning.
      const auto run = process::runSync({"nmap", "-sn", "-oX", "-", target.cidr}, opts);
      if (cancel && cancel->load(std::memory_order_relaxed))
        break;

      if (run.timedOut) {
        result.warnings.push_back(
            "Nmap host discovery timed out for " + target.cidr + " (" + target.adapterName + ")"
        );
        continue;
      }
      if (run.exitCode != 0) {
        result.warnings.push_back(
            "Nmap host discovery failed for "
            + target.cidr
            + " (exit "
            + std::to_string(run.exitCode)
            + ")"
        );
        continue;
      }

      auto parsed = parseNmapHostDiscoveryXml(run.out, target.adapterName);
      for (auto& obs : parsed) {
        if (onObservation)
          onObservation(obs);
        result.observations.push_back(std::move(obs));
      }
    }
    return result;
  }

} // namespace net::discovery
