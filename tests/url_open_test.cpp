#include "net/url_open.h"
#include "tests/test_check.h"
#include "tests/test_isolation.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sdbus-c++/sdbus-c++.h>
#include <string>
#include <thread>

namespace {
  using namespace std::chrono_literals;

  template <typename Predicate> bool waitUntil(Predicate&& ready) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
      if (std::invoke(ready)) {
        return true;
      }
      std::this_thread::sleep_for(5ms);
    }
    return std::invoke(ready);
  }

  std::string readFile(const std::filesystem::path& path) {
    std::ifstream file(path);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }
} // namespace

static void runChecks() {
  const nythera::test::ScopedTestEnv env({
      .prefix = "nythera-url-open",
      .isolateDbusSession = false,
      .requirePrivateDbusSession = true,
      .setXdgDirs = true,
  });
  const auto& root = env.work();
  std::filesystem::create_directories(env.data() / "applications");
  const nythera::test::ScopedEnvVar usePortals("GIO_USE_PORTALS", "1");
  const nythera::test::ScopedEnvVar useNixPortal("NIXOS_XDG_OPEN_USE_PORTAL", "1");
  const nythera::test::ScopedEnvVar activationToken("XDG_ACTIVATION_TOKEN", "parent-token");
  const nythera::test::ScopedEnvVar startupId("DESKTOP_STARTUP_ID", "parent-startup-id");

  const auto output = root / "launch.txt";
  const auto script = root / "browser.sh";
  {
    std::ofstream file(script);
    file
        << "#!/bin/sh\nprintf '%s\\n%s\\n%s' \"$XDG_ACTIVATION_TOKEN\" \"$DESKTOP_STARTUP_ID\" "
           "\"$1\" > '"
        << output.string()
        << "'\n";
  }
  {
    std::ofstream file(env.data() / "applications/nythera-url-test.desktop");
    file
        << "[Desktop Entry]\nType=Application\nName=URL test browser\nExec=/bin/sh "
        << script.string()
        << " %u\nStartupNotify=true\nMimeType=x-scheme-handler/https;\n";
  }
  {
    std::ofstream file(env.config() / "mimeapps.list");
    file << "[Default Applications]\nx-scheme-handler/https=nythera-url-test.desktop\n";
  }

  auto connection =
      sdbus::createSessionBusConnection(sdbus::ServiceName{"org.freedesktop.portal.Desktop"});
  auto portal =
      sdbus::createObject(*connection, sdbus::ObjectPath{"/org/freedesktop/portal/desktop"});
  std::mutex mutex;
  std::string receivedUri;
  std::string receivedToken;
  portal
      ->addVTable(
          sdbus::registerMethod("OpenURI").implementedAs(
              [&](const std::string&,
                  const std::string& uri,
                  const std::map<std::string, sdbus::Variant>& options) {
                std::scoped_lock lock(mutex);
                receivedUri = uri;
                if (const auto token = options.find("activation_token"); token != options.end()) {
                  receivedToken = token->second.get<std::string>();
                }
                return sdbus::ObjectPath{"/org/freedesktop/portal/desktop/request/test/open"};
              }
          )
      )
      .forInterface("org.freedesktop.portal.OpenURI");
  connection->enterEventLoopAsync();
  auto leaveEventLoop = nythera::test::makeScopeExit([&] { connection->leaveEventLoop(); });

  // An unregistered scheme exercises GIO's portal route on the private test bus.
  const std::string portalUri = "nythera-url-test://template/readme";
  TEST_CHECK(net::openInBrowser(portalUri, "portal-token"));
  TEST_CHECK(waitUntil([&] {
    std::scoped_lock lock(mutex);
    return receivedUri == portalUri;
  }));
  {
    std::scoped_lock lock(mutex);
    TEST_CHECK(receivedToken == "portal-token");
  }

  const std::string directUri = "https://example.invalid/template?value=a%20b&quoted='value'";
  TEST_CHECK(net::openInBrowser(directUri, "direct-token"));
  TEST_CHECK(waitUntil([&] {
    return readFile(output) == "direct-token\ndirect-token\n" + directUri;
  }));
  TEST_CHECK(std::string(std::getenv("XDG_ACTIVATION_TOKEN")) == "parent-token");
  TEST_CHECK(std::string(std::getenv("DESKTOP_STARTUP_ID")) == "parent-startup-id");

  TEST_CHECK(net::openInBrowser(directUri));
  TEST_CHECK(waitUntil([&] { return readFile(output) == "\n\n" + directUri; }));
}

int main() { return nythera::test::runTest(runChecks); }
