# ArSonLink Remote Help — experience and implementation design

Status: **DESIGN REVIEW only.** Remote Help extends the [R0/LAN plan](ARSONLINK_R0_LAN_REMOTE.md). No new network listener, backend, remote execution, service deployment or release dependency. The current standard-CEF mixer release stays independent.

[Figma: six editable states, actual existing brushed-metal and assistant assets](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1290-62). This is a concept, not a runnable prototype. Implement within the existing approved native mixer and reuse the actual channel, meter and FX editor components, not a new production renderer.

## User outcome

A novice with a silent mixer can get help from a trusted person in another city, even if they have no knowledge of audio devices, networking or ports. The local assistant first attempts normal autonomous recovery. If still stuck, it offers "Minta bantuan teman?" (one suggestion, never repetitive). ArSonLink is always discoverable from a small toolbar action. An owner sets the permission once per session, not once per fader move.

1. Owner selects **Minta bantuan**, shares a one-time link privately; copy a short code as an alternate. No public pairing registry. Link expires after 5 minutes; no connection or access before owner approval.
2. Helper on another device opens trusted HTTPS UI or selects **Bantu teman** in ArSonMix and joins. Display helper-provided name and a verification phrase; user checks it via existing conversation. A self-asserted name must not be labelled verified. No shared credentials.
3. Owner chooses **Izinkan atur mixer**, **Lihat saja**, or **Tolak**. Explain scope in one sentence. Read-only and write access are enforced at the host, not just UI. One helper per initial session.
4. An active mint toolbar strip shows who, role, and **Akhiri bantuan** at all times. Close a panel without ending session; stop revokes access immediately. Robot narrates meaningful accepted changes in short non-spamming bubbles; a change log can be expanded.
5. Helper uses a simplified mirror of actual mixer state. Basic faders/pan/mute first; device/route/FX editors appear only when underlying typed capabilities are implemented. Unsupported operations show a clear explanation, never a fake control. A beginner can continue local control. A remote drag does not seize local interaction; new local intent wins and pending stale remote updates are cancelled.
6. End revokes credentials and discards pending commands. Autosave persists the accepted mix; show "Setting terakhir tersimpan" only on successful save. Offer optional restore of the pre-session snapshot via the existing safe session-transition path; never roll back an already accepted local edit silently. Stop and network loss never stop the local engine or change its gain. Reconnection after loss requires valid session, fresh state and no replay; revocation never reconnects.

## Trust and transport

For internet help, choose a dedicated native client initially if simpler, plus a trusted HTTPS browser client after hosting qualification. Never use plain local HTTP with a PIN, public listening sockets, unrestricted remote desktop or reverse shell. No OS/filesystem control, file transfer, arbitrary plugin install/scripts, browser history, mic audio, or audio recording. Existing local browser and mixer do not become an exposed desktop feed.

Use audited WebRTC DataChannel + encrypted signaling with authenticated per-session ephemeral identity (or a vetted equivalent authenticated encrypted protocol). Bind the high-entropy (>=128-bit) one-time invite token and negotiated peer fingerprint to the owner approval. Short numeric code is a rendezvous alias, not an encryption key: strict expiration and per-code/service rate limits, no enumeration, no permanent user/device ID in links. Never write secrets into URL logs, analytics, or chat exports. If direct ICE is unavailable, use authenticated, short-lived TURN credentials and encrypted relay; no router configuration. Internet signaling/relay infrastructure, operator/privacy/security review and operating costs remain a distinct future milestone, not shipped by this document.

Only local mixer configuration and graph-validated meters are transmitted, not PCM. Optional remote audio audition would be a separate expressly enabled, visible feature and separate audio transport/privacy review; do not silently capture microphone/music or equate meter movement with listener hearing.

Use a scoped control-session lease, stable ChannelId/EdgeId/parameter IDs, session+request revision, bounded reliable commands and coalesced continuous controls, actual terminal ACK/readback. The single JUCE message-thread control owner remains decisive, same as R0. Never write audio graph from socket callback. Add hardware/FX operations only through their normal typed, qualified command paths, no raw shell, vendor dialog automation, raw global engine API or blanket reset. Device change uses existing route transaction/recovery and local fallback, preserving graph and continuity; MAIN controls and physical I/O are intentionally not admitted by R0, so do not advertise or activate until specifically implemented/tested. Protect local recording or active streaming through normal transitions, not modal blocks. Monitor scope remains separate and cannot modify other's output.

## Engineering sequence

- R1 LAN host-side scoped typed adapter + actual accepted ACK, bounded projection. One control-only phone/laptop, no public listener. Existing R0 policy stays conservative.
- R2 remote UI using same approved mixer identity. Read-only and basic mix over authenticated private connection; compact native panels, clear touch targets, V51 actual meter cells, Doto only where existing display uses it. Validate physical local audio at idle, drag bursts, disconnect, revoke.
- R3 extend to approved typed device/routing/FX actions, pre-session snapshot, active status, optional safe restore. Complete actual troubleshooting scenarios (missing device, wrong output, no mic signal, wrong FX order) using existing recovery. Do not claim whole mixer until capabilities match.
- R4 internet Remote Help with trusted signaling and relay, NAT traversal, threat model and service budget, least privileges, rate/size bounds and peer identity, two separate networks and one novice workflow. No new RT audio latency; measure callback load and drops while controlling. Do not hold existing standard CEF release for this feature.

Acceptance: invitation single-use and expiry; owner decline never enables writes; readonly cannot mutate; helper and owner see the same accepted values; local user cannot be locked out; stop revokes instantly; stale/replayed/oversize/disallowed intents denied; network loss/slow client never blocks audio; snapshot restore is explicit; no false save/status; no unrequested desktop/audio sharing; correct novice language, readable and compact UI. Actual Figma screen remains reference design, not runtime test.

## Primary benchmarks

- [Microsoft Quick Assist](https://support.microsoft.com/en-gb/windows/apps/solve-pc-problems-remotely-using-quick-assist): short join code, explicit allow, control request and obvious stop. Adapt scope to mixer only rather than copying broad desktop control.
- [Soundcraft Ui Series](https://www.soundcraft.com/en-US/product_families/ui-series): mobile/browser control with a familiar mixer surface.
- [Allen & Heath SQ+ permissions](https://support.allen-heath.com/hc/en-gb/articles/46600653572625-SQ-Setup): roles and specific parameter/control permissions.
- [Allen & Heath Qu-You](https://support.allen-heath.com/hc/en-gb/articles/4402946307089-Qu-Classic-What-is-Qu-You): separate monitor-only scope, not remote audio.
- [GP Mix changelog](https://gassanov.id/changelog): Indonesian mixer remote help and control benchmark.
- [WebRTC peer connections](https://webrtc.org/getting-started/peer-connections) and [TURN](https://webrtc.org/getting-started/turn-server): authenticated session design requires signaling and relay fallback in real Internet networks. [OWASP WebSocket security](https://cheatsheetseries.owasp.org/cheatsheets/WebSocket_Security_Cheat_Sheet.html): bounded payloads, authorization and monitoring principles.
