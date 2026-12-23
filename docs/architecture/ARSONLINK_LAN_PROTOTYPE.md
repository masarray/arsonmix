# ArSonLink R1 LAN transport prototype — development only

> Historical R1 baseline (superseded for current native-helper development by [ArSonLink R2 and internet extension decision](ARSONLINK_R2_REMOTE_HELP.md)). The tests and limitations below describe the original exact R1 milestone, not the current public release.

**Not enabled in ArSonMix, not a release dependency.** This is a native TLS
worker and helper transport with an exact typed scalar wire format, plus
standalone real loopback tests. The mock canonical strip fixture in that test
does not demonstrate actual JUCE/PCM dispatch, full mixer control or GUI.
The next step binds the worker to the existing serialized native CONTROL
owner and the separate modeless owner presentation. FullMixerSupport remains
the final one-consent product role; this first vertical slice is explicitly
limited to admitted implemented commands.

- The host explicitly binds one loopback/private IPv4 interface at an
  ephemeral port. No wildcard/public listeners, DNS lookup, UPnP, router
  ports, HTTP or browser bypass. Native helper uses exact certificate SHA256
  from the privately shared one-use invite before sending its token. No
  stored/shared private key, no automatic certificate warning bypass.
- OpenSSL 3 TLS 1.3, ephemeral P-256 key/cert and 128 random challenge bits.
  Connect returns before local approval; no command can be exchanged before
  the owner's one-time approve. At most one helper; close the listen socket
  after valid token use. Invite expires after 2 min; at most 4 attempts.
  The label is self-asserted, not identity proof; user confirms the known
  helper privately. Explicit local stop invalidates the control grant before
  worker cleanup; reject or link loss never stops the mixer.
- Private native invitation link is parseable via
  `LanInvite::parsePrivateLink`. No OS custom URI scheme registration or
  browser no-install claim. A native helper is required in this prototype.
- Worker owns sockets/TLS and only shared value state; no engine/window
  pointers, no network callback mutation, no blocking joins on audio/UI
  threads. Max 4 KiB frames, bounded SPSC/control queues, one request in
  flight, finite deadlines. Poll stop every 20 ms max on network wait; no
  auto-retry/replay on disconnect. PING/PONG doesn't touch UI or engine.
- Requests are strict tab-delimited `STATE\t<page>` or
  `SET\t<seq>\t<workspace>\t<device>\t<graph>\t<roster>\t<localFence>\t<op>\t<channel>\t<edge>\t<value>`.
  Lease is supplied by the local host, not the client. The decoder admits
  only six typed scalar operations, rejects arbitrary commands/extra fields/
  malformed values, and the native authorization/translation still decides
  scope, accepted identities and capability. The prototype cannot execute
  filesystem, arbitrary command, OS, VST-loading, browser or shell APIs.
- Standalone test runs actual encrypted TCP loopback with wrong-pin/token,
  consent, authenticated ping, scalar intent policy and ACK, replay and
  revoke checks. It uses an in-memory canonical strip fixture, not real PCM.
  Run with an independently reviewed OpenSSL 3 development package:
  `c++ -std=c++20 -O2 -Wall -Wextra -Werror -pedantic -pthread tests/remote_lan_loopback_test.cpp src/remote/LanTransport.cpp $(pkg-config --cflags --libs openssl) -o /tmp/arsonlink-loopback && /tmp/arsonlink-loopback`.
  A scoped Ubuntu runner exercises this test; no Windows, Chromium or user
  release artifact CI.
- Before any Windows production opt-in: explicitly pin approved OpenSSL
  version and artifact provenance, independently audit dependencies and
  package only reviewed binaries. No automatic download/dependency update,
  and no optional DLL distribution in the current CEF release.

## Opt-in native owner source (development only)

The native mixer now has an optional host coordinator under `ARMIX_ARSONLINK_LAN_DEV=ON` (OFF by default). This binds the retained owner panel and toolbar to the canonical `approvedNativeSnapshot`, `handleApprovedNativeControl`, and `deliverApprovedMixerAck` functions. It uses the existing control timer, stops locally before teardown, and never starts a listener until the owner clicks Invite. Only the six typed scalar controls admitted by the existing policy are supported. The helper is a native CLI developer tool (no mirror deck yet), using the copied private invitation, matching certificate suffix and one owner approval. Pass the exact reviewed OpenSSL 3 version via `ARMIX_ARSONLINK_OPENSSL_VERSION` to configure. No release packaging, Windows native raster, public-network relay, QR, complete local drag hooks or full mixer scope are claimed. The JUCE-core test uses actual native transformation and accepted readback in a fixture, not physical PCM. The existing default product build is unchanged.
