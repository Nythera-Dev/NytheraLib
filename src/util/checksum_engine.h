#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <gio/gio.h>
#include <memory>
#include <string>
#include <string_view>

namespace nythera::util::checksum {

  enum class Algorithm { Sha256, Sha512, Md5, Sha384, Sha1, Blake3, Xxh3_128 };

  struct Result {
    std::string hash;
    std::uint64_t bytes = 0;
  };

  using Progress = std::function<void(std::uint64_t completed, std::uint64_t total)>;
  using Consume = std::function<bool(std::string_view)>;

  class Hasher {
  public:
    explicit Hasher(Algorithm algorithm);
    ~Hasher();
    Hasher(const Hasher&) = delete;
    Hasher& operator=(const Hasher&) = delete;

    void update(std::string_view bytes);
    // Finalises the digest. Call once after the last update.
    [[nodiscard]] std::string finish();

  private:
    struct State;
    std::unique_ptr<State> m_state;
  };

  [[nodiscard]] const char* name(Algorithm algorithm) noexcept;
  [[nodiscard]] std::size_t hexLength(Algorithm algorithm) noexcept;
  [[nodiscard]] std::string normalize(std::string_view digest);
  [[nodiscard]] bool matches(std::string_view calculated, std::string_view expected);

  // Reads a stable regular file without following its final path component.
  [[nodiscard]] bool readRegular(
      const std::filesystem::path& path,
      GCancellable* cancellable,
      GError** error,
      const Progress& progress,
      const Consume& consume
  );
  [[nodiscard]] bool calculate(
      const std::filesystem::path& path,
      Algorithm algorithm,
      GCancellable* cancellable,
      Result& result,
      GError** error,
      const Progress& progress = {}
  );

} // namespace nythera::util::checksum
