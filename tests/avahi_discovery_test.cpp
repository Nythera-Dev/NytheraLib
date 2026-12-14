#include "net/discovery/avahi_discovery.h"

#include <iostream>
#include <string>

namespace {

  bool check(bool cond, const char* msg) {
    if (!cond)
      std::cerr << "FAIL: " << msg << '\n';
    return cond;
  }

} // namespace

int main() {
  using namespace net::discovery;
  bool ok = true;

  // 1. Decimal and single-character backslash escape unescaping
  ok &=
      check(unescapeAvahiText("My\\032NAS\\032Server") == "My NAS Server", "unescapes \\032 space");
  ok &= check(
      unescapeAvahiText("Google Inc\\. Google Nest Hub Max #2F34")
          == "Google Inc. Google Nest Hub Max #2F34",
      "unescapes \\. in service name"
  );
  ok &= check(unescapeAvahiText(R"(A\\B\;C)") == "A\\B;C", R"(unescapes \\ and \;)");
  ok &= check(unescapeAvahiText("plain") == "plain", "leaves plain text intact");

  // 2. Parse avahi-browse parsable output (standard + non-standard ports, IPv6, TXT metadata)
  const char* sample = R"(+;eno1;IPv4;Ignored Unresolved;_smb._tcp;local
=;eno1;IPv4;Synology\032NAS;_smb._tcp;local;nas.local;192.168.50.11;445;
=;eno1;IPv4;Custom\032SMB;_smb._tcp;local;alt.local;192.168.50.12;4445;
=;eno1;IPv6;Linux\032NFS;_nfs._tcp;local;fileserver.local;fd9a::20;2049;"path=/srv/media"
=;eno1;IPv4;Alt\032NFS;_nfs._tcp;local;fileserver.local;192.168.50.20;12049;"path=exports/public"
=;eno1;IPv4;Living\032Room\032TV;_googlecast._tcp;local;chromecast.local;192.168.50.31;8009;"md=Chromecast" "fn=Living Room TV"
)";

  const auto obs = parseAvahiBrowseOutput(sample);
  ok &= check(obs.size() == 5, "parsed 5 resolved '=' lines, ignored '+' line");
  if (obs.size() == 5) {
    ok &= check(obs[0].displayName == "Synology NAS", "unescaped SMB service name");
    ok &= check(
        obs[0].destinations.size() == 1 && obs[0].destinations[0].uri == "smb://192.168.50.11/",
        "standard SMB port 445 omitted from URI"
    );

    ok &= check(
        obs[1].destinations.size() == 1
            && obs[1].destinations[0].uri == "smb://192.168.50.12:4445/",
        "non-standard SMB port 4445 preserved"
    );

    ok &= check(
        obs[2].destinations.size() == 1
            && obs[2].destinations[0].uri == "nfs://[fd9a::20]/srv/media",
        "IPv6 bracketed NFS URI with path"
    );

    ok &= check(
        obs[3].destinations.size() == 1
            && obs[3].destinations[0].uri == "nfs://192.168.50.20:12049/exports/public",
        "non-standard NFS port 12049 and normalised leading slash preserved"
    );

    ok &= check(
        obs[4].avahiServices == std::vector<std::string>{"_googlecast._tcp"},
        "googlecast service recorded"
    );
    ok &= check(obs[4].metadataNotes.size() == 2, "md= and fn= TXT notes captured");
  }

  return ok ? 0 : 1;
}
