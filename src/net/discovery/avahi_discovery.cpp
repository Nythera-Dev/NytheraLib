#include "net/discovery/avahi_discovery.h"

#include "core/process/process.h"
#include "net/discovery/network_interfaces.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <vector>

namespace net::discovery {
  namespace {

    std::vector<std::string_view> splitSemicolon(std::string_view line) {
      std::vector<std::string_view> fields;
      std::size_t start = 0;
      while (start <= line.size()) {
        const std::size_t pos = line.find(';', start);
        if (pos == std::string_view::npos) {
          fields.push_back(line.substr(start));
          break;
        }
        fields.push_back(line.substr(start, pos - start));
        start = pos + 1;
      }
      return fields;
    }

    std::vector<std::string> parseTxtEntries(std::string_view rawTxt) {
      std::vector<std::string> entries;
      std::size_t i = 0;
      while (i < rawTxt.size()) {
        while (i < rawTxt.size() && (rawTxt[i] == ' ' || rawTxt[i] == '\t'))
          ++i;
        if (i >= rawTxt.size())
          break;
        if (rawTxt[i] == '"') {
          ++i;
          const std::size_t start = i;
          while (i < rawTxt.size() && rawTxt[i] != '"')
            ++i;
          entries.push_back(unescapeAvahiText(rawTxt.substr(start, i - start)));
          if (i < rawTxt.size() && rawTxt[i] == '"')
            ++i;
        } else {
          const std::size_t start = i;
          while (i < rawTxt.size() && rawTxt[i] != ' ' && rawTxt[i] != '\t')
            ++i;
          entries.push_back(unescapeAvahiText(rawTxt.substr(start, i - start)));
        }
      }
      return entries;
    }

    std::string formatUriHost(const std::string& ip, bool isIpv6) {
      return isIpv6 ? ("[" + ip + "]") : ip;
    }

    std::optional<std::uint16_t> parsePort(std::string_view text) {
      if (text.empty())
        return std::nullopt;
      std::uint16_t port = 0;
      const auto res = std::from_chars(text.data(), text.data() + text.size(), port);
      if (res.ec == std::errc{} && res.ptr == text.data() + text.size() && port > 0)
        return port;
      return std::nullopt;
    }

    std::string buildSmbUri(const std::string& ip, bool isIpv6, std::optional<std::uint16_t> port) {
      std::string uri = "smb://" + formatUriHost(ip, isIpv6);
      if (port && *port != 445)
        uri += ":" + std::to_string(*port);
      uri += '/';
      return uri;
    }

    std::string buildNfsUri(
        const std::string& ip,
        bool isIpv6,
        std::optional<std::uint16_t> port,
        std::string_view exportPath
    ) {
      std::string path = exportPath.empty() ? std::string("/") : std::string(exportPath);
      if (!path.starts_with('/'))
        path.insert(path.begin(), '/');
      std::string uri = "nfs://" + formatUriHost(ip, isIpv6);
      if (port && *port != 2049)
        uri += ":" + std::to_string(*port);
      uri += path;
      return uri;
    }

  } // namespace

  bool isAvahiBrowseAvailable() { return process::commandExists("avahi-browse"); }

  std::string unescapeAvahiText(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
      if (text[i] == '\\' && i + 3 < text.size()) {
        const auto d0 = text[i + 1];
        const auto d1 = text[i + 2];
        const auto d2 = text[i + 3];
        if (d0 >= '0' && d0 <= '9' && d1 >= '0' && d1 <= '9' && d2 >= '0' && d2 <= '9') {
          const int code = (d0 - '0') * 100 + (d1 - '0') * 10 + (d2 - '0');
          if (code > 0 && code <= 255) {
            out.push_back(static_cast<char>(code));
            i += 3;
            continue;
          }
        }
      }
      if (text[i] == '\\' && i + 1 < text.size()) {
        out.push_back(text[i + 1]);
        i += 1;
        continue;
      }
      out.push_back(text[i]);
    }
    return out;
  }

  std::vector<DiscoveryObservation> parseAvahiBrowseOutput(std::string_view output) {
    std::vector<DiscoveryObservation> observations;
    std::size_t pos = 0;
    while (pos < output.size()) {
      const std::size_t lineEnd = output.find('\n', pos);
      std::string_view line = lineEnd == std::string_view::npos ? output.substr(pos)
                                                                : output.substr(pos, lineEnd - pos);
      pos = lineEnd == std::string_view::npos ? output.size() : lineEnd + 1;

      if (!line.empty() && line.back() == '\r')
        line.remove_suffix(1);
      if (!line.starts_with("=;"))
        continue;

      const auto fields = splitSemicolon(line);
      // =;iface;proto;name;type;domain;hostname;address;port;txt
      if (fields.size() < 9)
        continue;

      const std::string adapter(fields[1]);
      const std::string serviceName = unescapeAvahiText(fields[3]);
      const std::string serviceType = unescapeAvahiText(fields[4]);
      const std::string rawHostname = unescapeAvahiText(fields[6]);
      const std::string rawAddress(fields[7]);
      const auto port = parsePort(fields[8]);
      const auto txtEntries =
          fields.size() >= 10 ? parseTxtEntries(fields[9]) : std::vector<std::string>{};

      bool isIpv6 = false;
      const std::string normIp = normalizeIpAddress(rawAddress, &isIpv6);
      const std::string normHost = normalizeHostname(rawHostname);
      if (normIp.empty() && normHost.empty())
        continue;

      DiscoveryObservation obs;
      obs.source = DiscoverySource::Avahi;
      obs.activeReachability = true;
      if (!serviceName.empty())
        obs.displayName = serviceName;
      if (!normHost.empty())
        obs.hostnames.push_back(normHost);
      if (!normIp.empty()) {
        if (isIpv6)
          obs.ipv6Addresses.push_back(normIp);
        else
          obs.ipv4Addresses.push_back(normIp);
      }
      if (!adapter.empty())
        obs.adapters.push_back(adapter);
      if (!serviceType.empty())
        obs.avahiServices.push_back(serviceType);

      std::string nfsExportPath;
      for (const auto& kv : txtEntries) {
        if (kv.starts_with("path="))
          nfsExportPath = kv.substr(5);
        if (kv.starts_with("model=")
            || kv.starts_with("md=")
            || kv.starts_with("fn=")
            || kv.starts_with("ty=")
            || kv.starts_with("path=")) {
          obs.metadataNotes.push_back(kv);
        }
      }

      const std::string destLabel =
          !serviceName.empty() ? serviceName : (!normHost.empty() ? normHost : normIp);
      if (serviceType == "_smb._tcp" && !normIp.empty()) {
        obs.destinations.push_back(
            FilesystemDestination{
                .protocol = FilesystemProtocol::Smb,
                .label = destLabel,
                .uri = buildSmbUri(normIp, isIpv6, port),
                .mountedPath = {},
            }
        );
        if (port)
          obs.openPorts.push_back(*port);
      } else if (serviceType == "_nfs._tcp" && !normIp.empty()) {
        obs.destinations.push_back(
            FilesystemDestination{
                .protocol = FilesystemProtocol::Nfs,
                .label = destLabel,
                .uri = buildNfsUri(normIp, isIpv6, port, nfsExportPath),
                .mountedPath = {},
            }
        );
        if (port)
          obs.openPorts.push_back(*port);
      } else if ((serviceType == "_http._tcp" || serviceType == "_https._tcp") && port) {
        obs.openPorts.push_back(*port);
      }

      observations.push_back(std::move(obs));
    }
    return observations;
  }

  AvahiDiscoveryResult runAvahiDiscovery(
      const std::shared_ptr<std::atomic<bool>>& cancel,
      const std::function<void(DiscoveryObservation)>& onObservation,
      std::chrono::milliseconds timeout
  ) {
    AvahiDiscoveryResult result;
    result.available = isAvahiBrowseAvailable();
    if (!result.available)
      return result;

    process::RunOptions opts;
    opts.timeout = timeout;
    opts.maxOutputBytes = 4U * 1024U * 1024U;
    opts.cancel = cancel;

    const auto run = process::runSync(
        {"avahi-browse",
         "--all",
         "--resolve",
         "--parsable",
         "--terminate",
         "--no-db-lookup",
         "--ignore-local"},
        opts
    );
    if (cancel && cancel->load(std::memory_order_relaxed))
      return result;

    if (run.timedOut) {
      result.warnings.emplace_back("Avahi discovery timed out");
      return result;
    }
    if (run.exitCode != 0) {
      result.warnings.push_back(
          "Avahi discovery failed (exit " + std::to_string(run.exitCode) + ")"
      );
      return result;
    }

    auto parsed = parseAvahiBrowseOutput(run.out);
    for (auto& obs : parsed) {
      if (onObservation)
        onObservation(obs);
      result.observations.push_back(std::move(obs));
    }
    return result;
  }

} // namespace net::discovery
