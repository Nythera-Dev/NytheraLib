// Adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
#include "net/discovery/ws_discovery_protocol.h"

#include <algorithm>
#include <charconv>
#include <gio/gio.h>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <memory>
#include <utility>

namespace net::discovery::wsd {
  namespace {

    constexpr const char* kSoap = "http://www.w3.org/2003/05/soap-envelope";
    constexpr const char* kOldDiscovery = "http://schemas.xmlsoap.org/ws/2005/04/discovery";
    constexpr const char* kDiscovery = "http://docs.oasis-open.org/ws-dd/ns/discovery/2009/01";
    constexpr const char* kOldAddressing = "http://schemas.xmlsoap.org/ws/2004/08/addressing";
    constexpr const char* kAddressing = "http://www.w3.org/2005/08/addressing";
    constexpr const char* kPublication = "http://schemas.microsoft.com/windows/pub/2005/07";

    using Document = std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)>;

    struct GCharDeleter {
      void operator()(gchar* ptr) const noexcept { g_free(ptr); }
    };
    using GCharPtr = std::unique_ptr<gchar, GCharDeleter>;

    template <typename T> struct GObjDeleter {
      void operator()(T* ptr) const noexcept {
        if (ptr != nullptr)
          g_object_unref(ptr);
      }
    };
    template <typename T> using GObjPtr = std::unique_ptr<T, GObjDeleter<T>>;

    std::string value(const xmlChar* text) {
      return text ? reinterpret_cast<const char*>(text) : "";
    }

    bool is(const xmlNode* node, const char* name, const char* space) {
      return node != nullptr
          && node->type == XML_ELEMENT_NODE
          && value(node->name) == name
          && node->ns != nullptr
          && value(node->ns->href) == space;
    }

    xmlNode* child(xmlNode* parent, const char* name, const char* space) {
      for (auto* node = parent ? parent->children : nullptr; node; node = node->next) {
        if (is(node, name, space))
          return node;
      }
      return nullptr;
    }

    std::string content(xmlNode* node) {
      if (!node)
        return {};
      auto* raw = xmlNodeGetContent(node);
      auto result = value(raw);
      xmlFree(raw);
      return result;
    }

    std::string trim(const std::string& text) {
      const auto first = text.find_first_not_of(" \t\r\n");
      return first == std::string::npos
          ? ""
          : text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
    }

    std::vector<std::string> words(const std::string& text) {
      std::vector<std::string> result;
      std::size_t offset = 0;
      while ((offset = text.find_first_not_of(" \t\r\n", offset)) != std::string::npos
             && result.size() < 32) {
        const auto end = text.find_first_of(" \t\r\n", offset);
        result.push_back(text.substr(offset, end == std::string::npos ? end : end - offset));
        if (end == std::string::npos)
          break;
        offset = end;
      }
      return result;
    }

    bool bounded(const xmlNode* node, unsigned depth, std::size_t& count) {
      for (; node; node = node->next) {
        if (++count > 4096 || depth > 32 || !bounded(node->children, depth + 1, count))
          return false;
      }
      return true;
    }

    Document document(std::string_view text, std::size_t limit) {
      Document result(nullptr, xmlFreeDoc);
      if (text.empty() || text.size() > limit || text.contains('\0'))
        return result;
      // No entity substitution, DTD loading, recovery or external resources. Reject DTDs before
      // reading content.
      result.reset(xmlReadMemory(
          text.data(),
          static_cast<int>(text.size()),
          nullptr,
          nullptr,
          XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING
      ));
      std::size_t count = 0;
      if (result
          && (result->intSubset
              || result->extSubset
              || !bounded(xmlDocGetRootElement(result.get()), 0, count)))
        result.reset();
      return result;
    }

    std::optional<std::uint64_t> number(xmlNode* node, const char* name) {
      auto* raw = xmlGetProp(node, reinterpret_cast<const xmlChar*>(name));
      const auto text = value(raw);
      xmlFree(raw);
      std::uint64_t result = 0;
      const auto parsed = std::from_chars(text.data(), text.data() + text.size(), result);
      return !text.empty() && parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size()
          ? std::optional(result)
          : std::nullopt;
    }

    bool computer(xmlNode* types) {
      return std::ranges::any_of(words(content(types)), [types](const auto& type) {
        const auto colon = type.find(':');
        const auto local = colon == std::string::npos ? type : type.substr(colon + 1);
        if (local != "Computer")
          return false;
        const auto prefix = colon == std::string::npos ? "" : type.substr(0, colon);
        const auto* space = xmlSearchNs(
            types->doc,
            types,
            prefix.empty() ? nullptr : reinterpret_cast<const xmlChar*>(prefix.c_str())
        );
        return space != nullptr && value(space->href) == kPublication;
      });
    }

    std::string escape(const std::string& text) {
      const GCharPtr escaped(g_markup_escape_text(text.c_str(), static_cast<gssize>(text.size())));
      return escaped ? std::string(escaped.get()) : std::string{};
    }

    std::string envelope(
        const std::string& id,
        const std::string& action,
        const std::string& to,
        const std::string& body,
        bool modern
    ) {
      const auto* addressing = modern ? kAddressing : kOldAddressing;
      const std::string reply = modern ? "<a:ReplyTo><a:Address>http://www.w3.org/2005/08/"
                                         "addressing/anonymous</a:Address></a:ReplyTo>"
                                       : "";
      return std::string(R"(<?xml version="1.0" encoding="utf-8"?><s:Envelope xmlns:s=")")
          + kSoap
          + "\" xmlns:a=\""
          + addressing
          + "\"><s:Header><a:Action>"
          + escape(action)
          + "</a:Action><a:MessageID>"
          + escape(id)
          + "</a:MessageID>"
          + reply
          + "<a:To>"
          + escape(to)
          + "</a:To></s:Header><s:Body>"
          + body
          + "</s:Body></s:Envelope>";
    }

    xmlNode* find(xmlNode* parent, const char* name, const char* space) {
      for (auto* node = parent ? parent->children : nullptr; node; node = node->next) {
        if (is(node, name, space))
          return node;
        if (auto* nested = find(node, name, space))
          return nested;
      }
      return nullptr;
    }

    std::string hostString(const Peer& peer, bool uriForm) {
      if (!peer.address.contains(':') || !peer.scope)
        return peer.address;
      return peer.address + (uriForm ? "%25" : "%") + std::to_string(peer.scope);
    }

  } // namespace

  std::vector<Message> parse(std::string_view xml) {
    const auto doc = document(xml, kPacketLimit);
    auto* root = doc ? xmlDocGetRootElement(doc.get()) : nullptr;
    if (!is(root, "Envelope", kSoap))
      return {};
    auto* header = child(root, "Header", kSoap);
    auto* body = child(root, "Body", kSoap);
    if (!header || !body)
      return {};
    std::string messageId;
    std::string relatesTo;
    for (const auto* addressing : {kAddressing, kOldAddressing}) {
      if (messageId.empty())
        messageId = trim(content(child(header, "MessageID", addressing)));
      if (relatesTo.empty())
        relatesTo = trim(content(child(header, "RelatesTo", addressing)));
    }
    xmlNode* sequence = nullptr;
    for (const auto* space : {kDiscovery, kOldDiscovery}) {
      if (!sequence)
        sequence = child(header, "AppSequence", space);
    }
    std::vector<Message> result;
    for (const auto* space : {kDiscovery, kOldDiscovery}) {
      const bool modern = space == std::string_view(kDiscovery);
      auto* matches = child(body, "ProbeMatches", space);
      if (matches) {
        for (auto* node = matches->children; node && result.size() < 64; node = node->next) {
          if (!is(node, "ProbeMatch", space))
            continue;
          const auto endpoint =
              trim(content(
                  child(child(node, "EndpointReference", kAddressing), "Address", kAddressing)
              ))
              + (child(node, "EndpointReference", kOldAddressing)
                     ? trim(content(child(
                           child(node, "EndpointReference", kOldAddressing),
                           "Address",
                           kOldAddressing
                       )))
                     : "");
          if (endpoint.empty())
            continue;
          result.push_back(
              Message{
                  .kind = Kind::Match,
                  .endpoint = endpoint,
                  .messageId = messageId,
                  .relatesTo = relatesTo,
                  .addresses = words(content(child(node, "XAddrs", space))),
                  .modern = modern,
                  .computer = computer(child(node, "Types", space)),
                  .instance = sequence ? number(sequence, "InstanceId") : std::nullopt,
                  .sequence = sequence ? number(sequence, "MessageNumber") : std::nullopt,
              }
          );
        }
      }
      if (auto* resolves = child(body, "ResolveMatches", space)) {
        for (auto* node = resolves->children; node && result.size() < 64; node = node->next) {
          if (!is(node, "ResolveMatch", space))
            continue;
          const auto endpoint =
              trim(content(
                  child(child(node, "EndpointReference", kAddressing), "Address", kAddressing)
              ))
              + (child(node, "EndpointReference", kOldAddressing)
                     ? trim(content(child(
                           child(node, "EndpointReference", kOldAddressing),
                           "Address",
                           kOldAddressing
                       )))
                     : "");
          if (endpoint.empty())
            continue;
          result.push_back(
              Message{
                  .kind = Kind::Resolve,
                  .endpoint = endpoint,
                  .messageId = messageId,
                  .relatesTo = relatesTo,
                  .addresses = words(content(child(node, "XAddrs", space))),
                  .modern = modern,
                  .computer = computer(child(node, "Types", space)),
                  .instance = sequence ? number(sequence, "InstanceId") : std::nullopt,
                  .sequence = sequence ? number(sequence, "MessageNumber") : std::nullopt,
              }
          );
        }
      }
      for (const auto& kind : {std::pair{Kind::Hello, "Hello"}, std::pair{Kind::Bye, "Bye"}}) {
        if (auto* node = child(body, kind.second, space)) {
          const auto endpoint =
              trim(content(
                  child(child(node, "EndpointReference", kAddressing), "Address", kAddressing)
              ))
              + (child(node, "EndpointReference", kOldAddressing)
                     ? trim(content(child(
                           child(node, "EndpointReference", kOldAddressing),
                           "Address",
                           kOldAddressing
                       )))
                     : "");
          if (endpoint.empty())
            continue;
          result.push_back(
              Message{
                  .kind = kind.first,
                  .endpoint = endpoint,
                  .messageId = messageId,
                  .relatesTo = relatesTo,
                  .addresses = words(content(child(node, "XAddrs", space))),
                  .modern = modern,
                  .computer = computer(child(node, "Types", space)),
                  .instance = sequence ? number(sequence, "InstanceId") : std::nullopt,
                  .sequence = sequence ? number(sequence, "MessageNumber") : std::nullopt,
              }
          );
        }
      }
    }
    return result;
  }

  std::string probe(const std::string& id, bool modern) {
    const auto* space = modern ? kDiscovery : kOldDiscovery;
    const auto* to = modern ? "urn:docs-oasis-open-org:ws-dd:ns:discovery:2009:01"
                            : "urn:schemas-xmlsoap-org:ws:2005:04:discovery";
    const auto* profile = modern ? "http://docs.oasis-open.org/ws-dd/ns/dpws/2009/01"
                                 : "http://schemas.xmlsoap.org/ws/2006/02/devprof";
    return envelope(
        id,
        std::string(space) + "/Probe",
        to,
        "<d:Probe xmlns:d=\""
            + std::string(space)
            + "\" xmlns:wsdp=\""
            + profile
            + "\"><d:Types>wsdp:Device</d:Types></d:Probe>",
        modern
    );
  }

  std::string resolve(const std::string& id, const std::string& endpoint, bool modern) {
    const auto* space = modern ? kDiscovery : kOldDiscovery;
    const auto* to = modern ? "urn:docs-oasis-open-org:ws-dd:ns:discovery:2009:01"
                            : "urn:schemas-xmlsoap-org:ws:2005:04:discovery";
    return envelope(
        id,
        std::string(space) + "/Resolve",
        to,
        "<d:Resolve xmlns:d=\""
            + std::string(space)
            + "\"><a:EndpointReference><a:Address>"
            + escape(endpoint)
            + "</a:Address></a:EndpointReference></d:Resolve>",
        modern
    );
  }

  std::string metadataRequest(const std::string& id, const std::string& endpoint, bool modern) {
    return envelope(id, "http://schemas.xmlsoap.org/ws/2004/09/transfer/Get", endpoint, "", modern);
  }

  std::string metadataName(std::string_view xml) {
    const auto doc = document(xml, kMetadataLimit);
    auto* root = doc ? xmlDocGetRootElement(doc.get()) : nullptr;
    auto* node = is(root, "Envelope", kSoap)
        ? find(child(root, "Body", kSoap), "Computer", kPublication)
        : nullptr;
    auto result = trim(content(node));
    result = trim(result.substr(0, result.find_first_of("/\\")));
    if (result.empty()
        || result.size() > 256
        || !g_utf8_validate(result.c_str(), static_cast<gssize>(result.size()), nullptr)) {
      return {};
    }
    for (const auto ch : result) {
      if (static_cast<unsigned char>(ch) < 32 || ch == 127)
        return {};
    }
    return result;
  }

  std::optional<MetadataTarget> metadataTarget(const std::string& uri, const Peer& peer) {
    const GObjPtr<GInetAddress> address(g_inet_address_new_from_string(peer.address.c_str()));
    if (!address
        || g_inet_address_get_is_any(address.get())
        || g_inet_address_get_is_multicast(address.get())
        || g_inet_address_get_is_loopback(address.get())) {
      return {};
    }
    GUri* parsed = g_uri_parse(uri.c_str(), G_URI_FLAGS_ENCODED, nullptr);
    if (!parsed)
      return {};
    const std::unique_ptr<GUri, decltype(&g_uri_unref)> owned(parsed, g_uri_unref);
    const std::string scheme = g_uri_get_scheme(parsed) ? g_uri_get_scheme(parsed) : "";
    const char* advertised = g_uri_get_host(parsed);
    if ((scheme != "http" && scheme != "https")
        || !advertised
        || !*advertised
        || g_uri_get_userinfo(parsed)
        || g_uri_get_fragment(parsed)
        || uri.size() > 4096
        || g_uri_get_port(parsed) == 0) {
      return {};
    }
    for (const char ch : std::string_view(advertised)) {
      if (static_cast<unsigned char>(ch) <= 32 || static_cast<unsigned char>(ch) >= 127)
        return {};
    }
    const GObjPtr<GInetAddress> numeric(g_inet_address_new_from_string(advertised));
    if (numeric && !g_inet_address_equal(numeric.get(), address.get()))
      return {};
    const std::string numericHost = hostString(peer, true);
    GUri* pinned = g_uri_build(
        G_URI_FLAGS_ENCODED,
        scheme.c_str(),
        nullptr,
        numericHost.c_str(),
        g_uri_get_port(parsed),
        g_uri_get_path(parsed),
        g_uri_get_query(parsed),
        nullptr
    );
    if (!pinned)
      return {};
    const GCharPtr text(g_uri_to_string(pinned));
    g_uri_unref(pinned);
    std::string authority = advertised;
    if (authority.contains(':'))
      authority = '[' + authority + ']';
    if (g_uri_get_port(parsed) != -1)
      authority += ':' + std::to_string(g_uri_get_port(parsed));
    return MetadataTarget{text ? std::string(text.get()) : std::string{}, std::move(authority)};
  }

  std::string smbUri(const Peer& peer) {
    const std::string address = hostString(peer, true);
    return "smb://" + (peer.address.contains(':') ? '[' + address + ']' : address) + '/';
  }

} // namespace net::discovery::wsd
