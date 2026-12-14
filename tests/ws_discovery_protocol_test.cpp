#include "net/discovery/ws_discovery_protocol.h"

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
  using namespace net::discovery::wsd;
  bool ok = true;

  // 1. Probe / Resolve generation & parsing
  {
    const std::string probeXml = probe("urn:uuid:1111", true);
    ok &= check(probeXml.contains("wsdp:Device"), "modern probe contains wsdp:Device");
    ok &= check(probeXml.contains("urn:uuid:1111"), "probe contains message ID");
  }

  // 2. Parse ProbeMatch with pub:Computer type
  {
    const char* matchXml = R"(<?xml version="1.0" encoding="utf-8"?>
      <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope"
                  xmlns:a="http://www.w3.org/2005/08/addressing"
                  xmlns:d="http://docs.oasis-open.org/ws-dd/ns/discovery/2009/01"
                  xmlns:pub="http://schemas.microsoft.com/windows/pub/2005/07">
        <s:Header>
          <a:MessageID>urn:uuid:resp-1</a:MessageID>
          <a:RelatesTo>urn:uuid:req-1</a:RelatesTo>
          <d:AppSequence InstanceId="42" MessageNumber="7"/>
        </s:Header>
        <s:Body>
          <d:ProbeMatches>
            <d:ProbeMatch>
              <a:EndpointReference><a:Address>urn:uuid:dev-1</a:Address></a:EndpointReference>
              <d:Types>pub:Computer</d:Types>
              <d:XAddrs>http://192.168.50.10:5357/wsd</d:XAddrs>
            </d:ProbeMatch>
          </d:ProbeMatches>
        </s:Body>
      </s:Envelope>)";
    const auto msgs = parse(matchXml);
    ok &= check(msgs.size() == 1, "parsed 1 ProbeMatch");
    if (msgs.size() == 1) {
      ok &= check(msgs[0].kind == Kind::Match, "kind is Match");
      ok &= check(msgs[0].computer, "computer type detected");
      ok &= check(msgs[0].relatesTo == "urn:uuid:req-1", "RelatesTo extracted");
      ok &= check(
          msgs[0].addresses.size() == 1 && msgs[0].addresses[0] == "http://192.168.50.10:5357/wsd",
          "XAddrs extracted"
      );
      ok &= check(msgs[0].instance == 42 && msgs[0].sequence == 7, "AppSequence extracted");
    }
  }

  // 3. Reject DTD / XXE
  {
    const char* dtdXml = R"(<?xml version="1.0"?>
      <!DOCTYPE foo [ <!ENTITY xxe "bad"> ]>
      <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope"><s:Header/><s:Body/></s:Envelope>)";
    ok &= check(parse(dtdXml).empty(), "DTD XML rejected");
    ok &= check(metadataName(dtdXml).empty(), "DTD metadata rejected");
  }

  // 4. Metadata name extraction
  {
    const char* metaXml = R"(<?xml version="1.0" encoding="utf-8"?>
      <s:Envelope xmlns:s="http://www.w3.org/2003/05/soap-envelope"
                  xmlns:pub="http://schemas.microsoft.com/windows/pub/2005/07">
        <s:Body>
          <pub:Computer>WIN-WORKSTATION/WORKGROUP</pub:Computer>
        </s:Body>
      </s:Envelope>)";
    ok &= check(metadataName(metaXml) == "WIN-WORKSTATION", "metadataName strips domain suffix");
  }

  // 5. Sender-pinned metadataTarget validation
  {
    const Peer peer{.address = "192.168.50.10", .scope = 0};
    const auto valid = metadataTarget("http://192.168.50.10:5357/wsd", peer);
    ok &= check(
        valid.has_value() && valid->uri == "http://192.168.50.10:5357/wsd",
        "matching IPv4 target accepted"
    );

    const auto mismatch = metadataTarget("http://192.168.50.99:5357/wsd", peer);
    ok &= check(!mismatch.has_value(), "mismatched IPv4 target rejected");

    const auto loopback = metadataTarget("http://127.0.0.1:5357/wsd", Peer{.address = "127.0.0.1"});
    ok &= check(!loopback.has_value(), "loopback peer rejected");

    const auto userinfo = metadataTarget("http://user:pass@192.168.50.10:5357/wsd", peer);
    ok &= check(!userinfo.has_value(), "userinfo URI rejected");
  }

  // 6. smbUri IPv4 & IPv6
  ok &= check(smbUri(Peer{.address = "192.168.50.10"}) == "smb://192.168.50.10/", "IPv4 smbUri");
  ok &= check(
      smbUri(Peer{.address = "fe80::1", .scope = 2}) == "smb://[fe80::1%252]/",
      "IPv6 scoped smbUri"
  );

  return ok ? 0 : 1;
}
