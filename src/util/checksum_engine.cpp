#include "util/checksum_engine.h"

#include <algorithm>
#include <array>
#include <blake3.h>
#include <cerrno>
#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>
#include <xxhash.h>

namespace nythera::util::checksum {
  namespace {
    struct AlgorithmInfo {
      const char* name;
      std::size_t length;
      GChecksumType glibType = G_CHECKSUM_SHA256;
    };
    constexpr std::array<AlgorithmInfo, 7> algorithms{{
        {"SHA-256", 64, G_CHECKSUM_SHA256},
        {"SHA-512", 128, G_CHECKSUM_SHA512},
        {"MD5", 32, G_CHECKSUM_MD5},
        {"SHA-384", 96, G_CHECKSUM_SHA384},
        {"SHA-1", 40, G_CHECKSUM_SHA1},
        {"BLAKE3", 64},
        {"XXH3-128", 32},
    }};

    const AlgorithmInfo& info(Algorithm algorithm) {
      return algorithms.at(static_cast<std::size_t>(algorithm));
    }

    std::string toHex(const std::uint8_t* data, std::size_t count) {
      constexpr std::string_view digits = "0123456789abcdef";
      std::string result(count * 2, '0');
      for (std::size_t i = 0; i < count; ++i) {
        result[i * 2] = digits[data[i] >> 4];
        result[i * 2 + 1] = digits[data[i] & 15];
      }
      return result;
    }
    bool sameSnapshot(const struct stat& a, const struct stat& b) {
      return a.st_dev == b.st_dev
          && a.st_ino == b.st_ino
          && a.st_size == b.st_size
          && a.st_mtim.tv_sec == b.st_mtim.tv_sec
          && a.st_mtim.tv_nsec == b.st_mtim.tv_nsec
          && a.st_ctim.tv_sec == b.st_ctim.tv_sec
          && a.st_ctim.tv_nsec == b.st_ctim.tv_nsec;
    }

    bool ioError(GError** error) {
      const int code = errno;
      g_set_error_literal(error, G_IO_ERROR, g_io_error_from_errno(code), g_strerror(code));
      return false;
    }

    bool changed(GError** error) {
      g_set_error_literal(
          error,
          G_IO_ERROR,
          G_IO_ERROR_BUSY,
          "File changed while it was being read."
      );
      return false;
    }

    // Check the opened descriptor, then compare it with the path at EOF. O_NOFOLLOW
    // closes the gap between menu eligibility and opening the selected file.
  } // namespace

  bool readRegular(
      const std::filesystem::path& path,
      GCancellable* cancellable,
      GError** error,
      const Progress& progress,
      const Consume& consume
  ) {
    if (g_cancellable_set_error_if_cancelled(cancellable, error))
      return false;
    struct stat entry{};
    if (lstat(path.c_str(), &entry) != 0)
      return ioError(error);
    if (!S_ISREG(entry.st_mode)) {
      g_set_error_literal(
          error,
          G_IO_ERROR,
          G_IO_ERROR_NOT_REGULAR_FILE,
          "Choose a regular local file. Symbolic links are not supported."
      );
      return false;
    }
    const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      return ioError(error);
    struct CloseFd {
      int fd;
      ~CloseFd() { close(fd); }
    } guard{fd};
    struct stat before{};
    if (fstat(fd, &before) != 0)
      return ioError(error);
    if (!S_ISREG(before.st_mode) || !sameSnapshot(entry, before))
      return changed(error);

    const auto total = static_cast<std::uint64_t>(before.st_size);
    std::array<char, 128 * 1024> buffer;
    std::uint64_t bytes = 0;
    if (progress)
      progress(0, total);
    for (;;) {
      if (g_cancellable_set_error_if_cancelled(cancellable, error))
        return false;
      const auto count = read(fd, buffer.data(), buffer.size());
      if (count < 0) {
        if (errno == EINTR)
          continue;
        return ioError(error);
      }
      if (count == 0)
        break;
      bytes += static_cast<std::uint64_t>(count);
      if (bytes > total)
        return changed(error);
      if (!consume(std::string_view(buffer.data(), static_cast<std::size_t>(count))))
        return false;
      if (progress)
        progress(bytes, total);
    }
    struct stat after{}, current{};
    if (fstat(fd, &after) != 0)
      return ioError(error);
    if (lstat(path.c_str(), &current) != 0
        || bytes != total
        || !S_ISREG(current.st_mode)
        || !sameSnapshot(before, after)
        || !sameSnapshot(before, current))
      return changed(error);
    return !g_cancellable_set_error_if_cancelled(cancellable, error);
  }

  std::string_view trim(std::string_view text) {
    while (!text.empty() && g_ascii_isspace(text.front()))
      text.remove_prefix(1);
    while (!text.empty() && g_ascii_isspace(text.back()))
      text.remove_suffix(1);
    return text;
  }

  struct Hasher::State {
    explicit State(Algorithm value) : algorithm(value) {
      if (algorithm == Algorithm::Blake3) {
        blake3_hasher_init(&blake);
      } else if (algorithm == Algorithm::Xxh3_128) {
        xxhash.reset(XXH3_createState());
        if (!xxhash)
          throw std::bad_alloc();
        XXH3_128bits_reset(xxhash.get());
      } else {
        glib.reset(g_checksum_new(info(algorithm).glibType));
        if (!glib)
          throw std::bad_alloc();
      }
    }

    Algorithm algorithm;
    std::unique_ptr<GChecksum, decltype(&g_checksum_free)> glib{nullptr, g_checksum_free};
    std::unique_ptr<XXH3_state_t, decltype(&XXH3_freeState)> xxhash{nullptr, XXH3_freeState};
    blake3_hasher blake;
  };

  Hasher::Hasher(Algorithm algorithm) : m_state(std::make_unique<State>(algorithm)) {}
  Hasher::~Hasher() = default;

  void Hasher::update(std::string_view bytes) {
    if (m_state->glib) {
      while (!bytes.empty()) {
        const auto count = std::min(bytes.size(), static_cast<std::size_t>(G_MAXSSIZE));
        g_checksum_update(
            m_state->glib.get(),
            reinterpret_cast<const guchar*>(bytes.data()),
            static_cast<gssize>(count)
        );
        bytes.remove_prefix(count);
      }
    } else if (m_state->xxhash) {
      XXH3_128bits_update(m_state->xxhash.get(), bytes.data(), bytes.size());
    } else {
      blake3_hasher_update(&m_state->blake, bytes.data(), bytes.size());
    }
  }

  std::string Hasher::finish() {
    if (m_state->glib)
      return g_checksum_get_string(m_state->glib.get());
    if (m_state->xxhash) {
      XXH128_canonical_t canonical{};
      XXH128_canonicalFromHash(&canonical, XXH3_128bits_digest(m_state->xxhash.get()));
      return toHex(canonical.digest, sizeof(canonical.digest));
    }
    std::array<std::uint8_t, BLAKE3_OUT_LEN> digest{};
    blake3_hasher_finalize(&m_state->blake, digest.data(), digest.size());
    return toHex(digest.data(), digest.size());
  }

  const char* name(Algorithm algorithm) noexcept { return info(algorithm).name; }
  std::size_t hexLength(Algorithm algorithm) noexcept { return info(algorithm).length; }

  std::string normalize(std::string_view digest) {
    std::string result(trim(digest));
    std::ranges::transform(result, result.begin(), [](char value) {
      return g_ascii_tolower(value);
    });
    return result;
  }

  bool matches(std::string_view calculated, std::string_view expected) {
    return normalize(calculated) == normalize(expected);
  }

  bool calculate(
      const std::filesystem::path& path,
      Algorithm algorithm,
      GCancellable* cancellable,
      Result& result,
      GError** error,
      const Progress& progress
  ) {
    Hasher hasher(algorithm);
    std::uint64_t bytes = 0;
    if (!readRegular(path, cancellable, error, progress, [&](std::string_view chunk) {
          hasher.update(chunk);
          bytes += chunk.size();
          return true;
        }))
      return false;
    result = {hasher.finish(), bytes};
    return true;
  }

} // namespace nythera::util::checksum
