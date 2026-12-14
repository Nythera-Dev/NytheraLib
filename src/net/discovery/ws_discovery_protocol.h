// Adapted from Luciole (noctalia-dev), MIT. See LICENSE.luciole.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace net::discovery::wsd {

  inline constexpr std::size_t kPacketLimit = 65536;
  inline constexpr std::size_t kMetadataLimit = 262144;

  enum class Kind : std::uint8_t { Match, Resolve, Hello, Bye };

  struct Message {
    Kind kind = Kind::Match;
    std::string endpoint;
    std::string messageId;
    std::string relatesTo;
    std::vector<std::string> addresses;
    bool modern = false;
    bool computer = false;
    std::optional<std::uint64_t> instance;
    std::optional<std::uint64_t> sequence;
  };

  struct Peer {
    std::string address;
    std::uint32_t scope = 0;
    bool operator==(const Peer&) const = default;
  };

  struct MetadataTarget {
    std::string uri;
    std::string host;
  };

  [[nodiscard]] std::vector<Message> parse(std::string_view xml);
  [[nodiscard]] std::string probe(const std::string& id, bool modern);
  [[nodiscard]] std::string
  resolve(const std::string& id, const std::string& endpoint, bool modern);
  [[nodiscard]] std::string
  metadataRequest(const std::string& id, const std::string& endpoint, bool modern = false);
  [[nodiscard]] std::string metadataName(std::string_view xml);
  // Metadata connects only to the numeric discovery sender, with the advertised HTTP host
  // preserved.
  [[nodiscard]] std::optional<MetadataTarget>
  metadataTarget(const std::string& uri, const Peer& peer);
  [[nodiscard]] std::string smbUri(const Peer& peer);

} // namespace net::discovery::wsd
