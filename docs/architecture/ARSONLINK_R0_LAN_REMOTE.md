# ArSonLink: LAN remote mixer and personal monitor (R0 design)

**Status:** Design + isolated, typed CONTROL permission policy draft. No socket,
pairing, remote client, enabled control, live DSP or release claim. This work
does not block the current standard CEF mixer release. All remote features are
opt-in and disabled until real qualification. Keep the approved mixer GUI.

## Product direction

- **Remote Mixer:** choose Remote in the desktop mixer; show a one-time QR;
  approve the specific phone/tablet and its scope. Faders, pan, mute, and
  accepted send levels match actual mixer readback. Optional solo only for
  explicitly permitted operator roles. No physical I/O, patch, file, plugin
  install, global output/transport or arbitrary command API in R1.
- **Personal Monitor:** assign one proven independent AUX sink, and only the
  existing sends into it. A group feeding MAIN or MAIN-copy MON is not an
  independent monitor. A performer cannot change source faders or MAIN mix.
  A monitor without current native independence proof is unavailable.
- **Remote Help (later):** operator invites a specific helper; expiry, visible
  role/scope, Stop and revoke. No unattended access, file transfer, desktop
  control, microphone capture or inbound router port forwarding. Use outbound
  authenticated encrypted connections through an audited service only after
  explicit product/hosting qualification.

## Secure QR: no account is not the same as no installation

A physical QR carries endpoint/protocol, an expiring one-use challenge with
at least 128 random bits, and exact host public-key fingerprint. Desktop
approval binds scope to the verified peer. No secrets in query logs or
analytics; store only optional revocable credentials in OS-protected storage.
Remote is OFF by default; session list, Stop all and revocation stay visible.
A reconnect obtains fresh accepted state; no command replay or auto-restoring
unconfirmed changes. On disconnect, the existing DSP mix is untouched.

**Recommended offline R1:** a compact ArSonPlay/desktop **control-only** client
using a vetted TLS implementation and exact per-install public-key pin from
the physical QR. No account or Internet needed; client installation required.
Do not weaken trust checks or pin a shared shipped key.

**Browser-first no-install:** a browser cannot securely authenticate a
locally served private-IP HTTP page with a PIN alone, nor silently trust an
arbitrary self-signed certificate. Real options:
1. local HTTPS/WSS with valid per-device hostname/certificate and LAN DNS;
   managed DNS-01 or enterprise CA provisioning may require infrastructure.
   Never distribute a wildcard/identical TLS private key in app installations.
2. a trusted HTTPS web app plus authenticated, expiring signaling and
   WebRTC DataChannel; cryptographically bind peer fingerprints to the
   physical QR/session and local approval. Media capture disabled, control
   only. LAN P2P can continue after setup, but initial page/signaling needs
   connectivity or prior provisioning.

Prefer option 1 where managed DNS/trust exists; option 2 is possible for a
no-install public UX with a signaling service. Native R1 is the simplest
fully offline path. Never treat plain HTTP/Wi-Fi isolation, origin checks or
self-signed browser bypass as equivalent to authenticated encryption.

## Canonical implementation boundary

- R0: `engine/remote/RemoteIntentPolicy.h` borrows existing
  `engine/core/DynamicChannelRoster.h` types and accepted graph rows. Input
  is a typed intent, trusted local grant, current workspace/device/graph/roster
  revision, current lease/last sequence and host-qualified monitor sink.
  The policy has no storage, networking, PCM, or source-of-truth duplication;
  tests reject cross-scope, stale, expired, malformed, ambiguous, primary route
  and replay attempts. It intentionally limits R1 strip control to INPUT,
  GROUP and FX-return; MAIN/MON global controls remain local. Personal
  monitor master and sends have no remote boost; native device/volume
  safety remains in force.
- R1: Implement a bounded single-consumer remote CONTROL pump. After
  authentication, map only approved typed operations to
  `integration/ApprovedNativeControlIntent.h` through the existing
  `src/Main.cpp::handleApprovedNativeControl` on the JUCE message thread.
  This validator and the native callback ACK remain decisive; R0 permission
  is not a capability or PCM admission. Consume sequence at the serialized
  owner; correlate exact session/request ID to terminal ACK and later
  accepted readback (`finishApprovedNativeControl` explicitly prevents
  optimistic publication). Do not expose generic `onAction` or engine APIs.
- Publish scoped, filtered projection of real canonical strip/edge state and
  graph-validated meters (`src/native_mixer/CanonicalMixerProjection.h`).
  Do not export raw engine status, paths, device inventory or unrelated
  channels. Distinguish unavailable from genuine silence. Subsequent
  snapshots reflect actual local edits, not client predictions.
- Transport and serialization run outside PCM. Bounded sessions, messages,
  queues and pending bytes; no allocation, TLS, I/O, blocking or unbounded
  loop on audio callback. Coalesce continuous fader/monitor drags per target,
  preserve ordered discrete operations and explicit rejection on overload.
  Reliable controls/ACK precede latest-only meter frames (initial 10–20 Hz
  adaptive, visible bank only). Slow client drops, never backpressures DSP.
- For WebSocket check exact Host/Origin, trusted transport and authorization
  on handshake and each message. No generic file server, permissive CORS,
  public listener, automatic UPnP or port exposure. Restrict explicit local
  interface/firewall scope, stop when disabled/revoked. Bound rate/payload,
  schema-validate at decode, reject unexpected types/ops/fields and sanitize
  logs. Store grants/sequence at owner only, never trust an ID from QR or
  request without authentication and scope.

## Milestones / acceptance

1. R0 standalone C++20 pure authorization policy and compile-time tests; no
   production enablement. Run from repo root:
   `c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsyntax-only tests/remote_intent_policy_test.cpp`.
2. R1 LAN authenticated transport + canonical control-only adapter and filtered
   snapshot/ACK. First usable prototype two clients same private Wi-Fi:
   desktop local edit updates client; client request maps same native target;
   reader cannot mutate; stale/replayed/unknown/oversize command rejected;
   disconnect/revocation drops pending work without changing current mix.
3. R2 mobile UI + QR, accepted faders and meter, real Android/iOS/desktop
   selected-client testing. Compare measured callback load, deadline misses,
   audio continuity and latency with baseline; no new render callback or
   audio path/FIFO. No claims before measurements. Browser path requires
   selected trust/provisioning strategy above.
4. R3 personal monitor with **real native sink isolation** and owner assignment.
   Existing acknowledged EdgeIds only. Two independent clients, compare
   physical MAIN and assigned monitor; user can adjust own monitor without
   changing MAIN. Do not infer this from a group label or synthetic graph.
5. Separate internet Remote Help qualification and privacy/security review.
   Wire approved parameter-ID/ACK controls for FX after basic control is
   stable; no arbitrary vendor editor bridge.

Benchmarks: [GP Mix release notes](https://gassanov.id/changelog) and
[GP Mix manual](https://dl.gassanov.id/docs/gp-mix/2.2.0/GP-Mix-Manual-Windows-id.pdf);
[Allen & Heath SQ permissions](https://support.allen-heath.com/hc/en-gb/articles/45947065818769-SQ-Setup);
[Behringer XiQ personal monitoring](https://www.behringer.com/en/products/0603-ADO).
Primary protocol/security guidance: [TLS 1.3 RFC 9846](https://datatracker.ietf.org/doc/rfc9846/),
[WebSocket RFC 6455](https://datatracker.ietf.org/doc/rfc6455/),
[OWASP WebSocket Security](https://cheatsheetseries.owasp.org/cheatsheets/WebSocket_Security_Cheat_Sheet.html),
[WebRTC DataChannels RFC 8831](https://datatracker.ietf.org/doc/rfc8831/),
[WebRTC peer security RFC 8827](https://datatracker.ietf.org/doc/rfc8827/),
[Let's Encrypt local certificates](https://letsencrypt.org/docs/certificates-for-localhost/).
