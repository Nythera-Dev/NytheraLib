#include "util/checksum.h"

#include "util/checksum_engine.h"

#include <array>
#include <fstream>

namespace nythera::util {

  std::string fileMd5Hex(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
      return {};
    }

    checksum::Hasher hasher(checksum::Algorithm::Md5);

    std::array<char, 8192> buffer{};
    while (in) {
      in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const std::streamsize bytesRead = in.gcount();
      if (bytesRead > 0) {
        hasher.update({buffer.data(), static_cast<std::size_t>(bytesRead)});
      }
    }

    return in.bad() ? std::string{} : hasher.finish();
  }

} // namespace nythera::util
