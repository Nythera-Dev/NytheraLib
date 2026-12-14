#include "test_isolation.h"
#include "util/checksum_engine.h"

#include <array>
#include <fstream>

int main() {
  return nythera::test::runTest([] {
    using namespace nythera::util::checksum;
    const nythera::test::ScopedTestEnv env({.prefix = "nythera-checksum-engine"});
    const auto file = env.root() / "input";
    std::ofstream(file) << "abc";
    constexpr std::array algorithms{
        Algorithm::Sha256,
        Algorithm::Sha384,
        Algorithm::Sha512,
        Algorithm::Blake3,
        Algorithm::Xxh3_128,
        Algorithm::Md5,
        Algorithm::Sha1
    };
    for (const auto algorithm : algorithms) {
      Hasher incremental(algorithm);
      incremental.update("a");
      incremental.update("bc");
      const auto digest = incremental.finish();
      TEST_CHECK(digest.size() == hexLength(algorithm));
      Result fromFile;
      g_autoptr(GError) error = nullptr;
      std::uint64_t progress = 0;
      TEST_CHECK(calculate(file, algorithm, nullptr, fromFile, &error, [&](auto bytes, auto total) {
        TEST_CHECK(total == 3 && bytes >= progress);
        progress = bytes;
      }));
      TEST_CHECK(!error && fromFile.bytes == 3 && progress == 3 && matches(fromFile.hash, digest));
    }

    g_autoptr(GCancellable) cancel = g_cancellable_new();
    g_autoptr(GError) error = nullptr;
    Result result;
    TEST_CHECK(!calculate(file, Algorithm::Blake3, cancel, result, &error, [&](auto bytes, auto) {
      if (bytes)
        g_cancellable_cancel(cancel);
    }));
    TEST_CHECK(g_error_matches(error, G_IO_ERROR, G_IO_ERROR_CANCELLED) && result.hash.empty());
  });
}
