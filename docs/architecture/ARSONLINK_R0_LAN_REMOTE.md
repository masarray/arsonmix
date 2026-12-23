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
- **Final Remote Help scope: FullMixerSupport.** One explicit, session-bound
  owner consent grants the trusted helper the complete mixer-specific surface
  (MAIN, channels, gain, FX parameters/presets and rack, routing, audio I/O,
  transport/project controls where supported). The novice can remain passive;
  do not require a new permission for every step. R0/R1's limited command set
  is engineering scope only, not the final role. No general PC/OS/filesystem,
  shell, microphone streaming, credentials or arbitrary vendor automation.
  Existing native transition/readback semantics still delimit what executes.
  Add every capability via its existing typed, qualified mixer path, then
  expose full scope once implemented; never fake partial support as full.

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
  revision, current lease/last sequence, host-owned per-parameter local-edit
  fence and host-qualified monitor sink/output-binding proof.
  The policy has no storage, networking, PCM, or source-of-truth duplication;
  tests reject cross-scope, stale, expired, malformed, ambiguous, primary route,
  replay, stale local-edit and stale output-binding proof attempts. It intentionally limits R1 strip control to INPUT,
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

## Senior lifecycle audit — canonical owner, no global blocking

The actual host has one JUCE message-thread owner for native intents
(`src/Main.cpp::handleApprovedNativeControl` and
`finishApprovedNativeControl`). FX/routing and device changes already have
async preparation, epoch/identity comparison and later terminal ACKs. Existing
`workspaceGeneration_` starts at **zero** and startup restore adopts the
saved UUID without incrementing it; zero is a valid workspace identity when
the local grant/lease and all nonzero native device/graph/roster revisions
match. Never send a false "not ready" for a healthy first mixer.

Topology revisions deliberately do not advance for scalar controls:
`DynamicChannelRoster::rememberLiveMix` updates live state instead. MIDI
also mutates through `NativeMidiHost::tick` without passing the general GUI
intent dispatcher. Therefore rev/roster alone cannot guarantee local priority.
Keep a bounded, host-owned fence keyed by exact operation + ChannelId + EdgeId,
allocated only for actual exposed canonical targets for active sessions.
It is arbitration metadata, not a duplicated mixer state. Rotate the
generation before any local desktop/MIDI/assistant edit and at local
gesture completion; include it in scoped accepted view. Remote echoes it,
never supplies an authoritative generation. A pending request must be
checked against the fresh target and local fence on the CONTROL owner at
dequeue immediately before native translation. If local input is active,
only that target is temporarily local-owned; release emits a new generation,
invalidating updates queued during the gesture. Other channels/parameters
continue. Rotate once for discrete local edits; coalesce continuous controls
without resetting their generation after every accepted remote drag. Local
cancellation, pointer-up, focus loss, device/revision change and session end
must clear the temporary local ownership. No global lock, no queue wait for
gesture completion. Implement hooks at every accepted local mutation path,
including MIDI, hotkey, assistant/native editors, not only one UI route.

Monitor proof must additionally be stamped with the same workspace/device/
graph/roster and **current admitted output-binding generation**. The latter
is owned by native route admission and changes for output rebinding, sink
loss or fallback even if graph IDs/roles survive. Revoke proof immediately
when route is interrupted, and re-admit automatically when a genuinely
independent sink is requalified. Existing `CheckpointStamp` includes output
selection revisions, but is not alone physical isolation proof. Do not use
device labels, client flags, or assumed AUX role as admission.

One bounded ingress per session; network never calls the engine. Accept one
serialized CONTROL iteration with an explicit work/tick budget; prioritize
local audio recovery, revoke/stop, and local edit over remote. Queue typed
scalar commands (latest per target) without carrying a borrowed inventory
pointer past dispatch. Coalesce **only within ordered continuous segments**;
do not move fader updates past discrete mute, topology or transaction
barriers. Revalidate active lease/expiry, sequence, target, role, owner
fence and accepted native graph immediately at dispatch. Retire ingress
sequence once upon handling (including reject/supersede); use server-owned
session/request IDs, not global GUI's bounded 512-ID dedup as durable
network replay protection. Do not requeue stale/disconnected or revoked
commands; fresh accepted values plus a new gesture suffice. Slow client or
queue full: reject/supersede its work with explicit result, never backpressure
the local message/audio threads. Shutdown stops accepting, invalidates
leases/queues and closes transport on its worker; no join/wait on PCM or
JUCE message owner. A network worker lifetime must never retain a window or
processor pointer; callbacks post generation-scoped messages, not native
mutations, and are ignored after shutdown.

R0/R1 writes are synchronous scalar controls only. Full support structural
and device/FX intents use normal canonical preparation, admission and
continuity path; no duplicate recovery loop and no requirement that a peer
remain online for local autonomous device recovery. Recheck live lease
and workspace/route identity before each **pre-commit** continuation of
an asynchronous remote operation. If revoke wins before the commit, retire
the pending operation without applying it. Already admitted local/native
commit is not magically reversible; if revoke occurs after commit, stop
new work and let native transaction settle safely, report actual accepted
local state, don't feed a revoked peer. Do not cancel audio/device mirrors
or run a second transaction blindly to compensate. Capability-unavailable
commands receive reason and current truthful state; helper can still view
and help, and local engine continues. Offline logical controls need the
separate native logical workspace/commit path, never a fake graph. For
physical output recovery, use existing audio recovery/route admission, not
a remote-created fallback or disabled guard.

Native ACK is a terminal command result followed by later authoritative
readback; do not render success or "sound working" from the request alone.
A native setter ACK is not physical PCM proof, and one rejected remote
command is not a disabled mixer. Distinct pending, rejected/superseded,
accepted and stale-view signals support immediate feedback; clients draw a
local pending ghost only until actual readback. Snapshots carry sequence
and current accepted authority, with invalidation/resync after any graph/
workspace/device transition. No optimistic or copied audio state.

A pre-help snapshot is an immutable existing session checkpoint, not a
second active session. Save final accepted local state asynchronously and
only claim persistence after successful save. On end/revoke, never auto
restore. Safe optional undo restores only still-owned remote modifications
with exact target/value/revision match (skip intervening local/MIDI edits);
structural/FX/device restore requires explicit review and the existing
archive/open transition with latest-state compare. Save failure leaves the
current audible mix usable and reports failure, never silently rolls back.
Helper consent is one full mixer grant, not a sequence of per-operation
prompts, while all transitions retain these native correctness boundaries.

## Milestones / acceptance

1. R0 standalone C++20 pure authorization policy and compile-time tests; no
   production enablement. Run from repo root:
   `c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsyntax-only tests/remote_intent_policy_test.cpp`.
2. R1 LAN authenticated transport + canonical control-only adapter and filtered
   snapshot/ACK. First usable prototype two clients same private Wi-Fi:
   desktop local edit updates client; client request maps same native target;
   reader cannot mutate; stale/replayed/unknown/oversize command rejected;
   disconnect/revocation drops pending work without changing current mix;
   local/MIDI same-target takeover, late queued drag after release, unrelated
   target concurrency, cold workspace generation zero and stale output proof
   are explicit regression cases.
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
