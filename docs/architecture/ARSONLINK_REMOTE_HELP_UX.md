# ArSonLink Remote Help — experience and implementation design

Status: **DESIGN REVIEW only.** Remote Help extends the [R0/LAN plan](ARSONLINK_R0_LAN_REMOTE.md). No new network listener, backend, remote execution, service deployment or release dependency. The current standard-CEF mixer release stays independent.

[Figma: six editable states, actual existing brushed-metal and assistant assets](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1290-62). [Full mixer native mirror and compact session status](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1296-218), plus [helper join](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1297-1145). These are concept designs, not runnable prototypes. Implement within the existing approved native mixer and reuse the actual channel, meter and FX editor components, not a new production renderer.

## User outcome

A novice with a silent mixer can get help from a trusted person in another city, even if they have no knowledge of audio devices, networking or ports. The local assistant first attempts normal autonomous recovery. If still stuck, it offers "Minta bantuan teman?" (one suggestion, never repetitive). ArSonLink is always discoverable from a small toolbar action. An owner sets permission once per session, not per operation. Final **FullMixerSupport** lets a trusted helper set up the entire mixer while the novice may remain passive. Basic faders-only R1 is developmental, not the intended finished help experience.

1. Owner selects **Minta bantuan**, shares a one-time link privately; copy a short code as an alternate. No public pairing registry. Link expires after 5 minutes; no connection or access before owner approval.
2. Helper on another device opens trusted HTTPS UI or selects **Bantu teman** in ArSonMix and joins. Display helper-provided name and a verification phrase; user checks it via existing conversation. A self-asserted name must not be labelled verified. No shared credentials.
3. Owner chooses **Izinkan kendali penuh** (FullMixerSupport) or **Tolak**. Do not add a read-only choice to the beginner flow; separate optional view-only roles may exist elsewhere. Explain that full mixer access includes MAIN, audio I/O, routing, FX and other implemented mixer controls, not the computer, filesystem or credentials. Consent is session-wide; do not ask approval for each adjustment. Read-only and full mixer access are enforced by the host, not just UI. One helper per initial session. Until full canonical coverage is genuinely implemented, clearly label test builds as limited and do not offer a misleading full control grant.
4. An active mint toolbar strip shows who, role, and **Akhiri bantuan** at all times. Close a panel without ending session; stop revokes access immediately. Robot narrates meaningful accepted changes in short non-spamming bubbles; a change log can be expanded.
5. Helper uses a full mirror of the approved mixer with actual native deck components, real bank navigation and complete controls; phone uses banked touch-oriented views, not a tiny desktop clone. Development milestone starts with basic faders/pan/mute; device/route/FX editors appear only when underlying typed capabilities are implemented. Unsupported operations show a clear explanation, never a fake control. A beginner can continue local control. A remote drag does not seize local interaction; new local desktop/MIDI intent wins on the same target, pending stale remote updates are cancelled, and other controls remain available. A per-target generation issued by the local owner is rechecked at dispatch; no global control lock or per-action consent.
6. End revokes credentials and discards pending commands. Autosave persists the accepted mix; show "Setting terakhir tersimpan" only on successful save. Offer optional undo of still-current remote changes via the existing safe session-transition path; preserve intervening owner/MIDI edits. A full pre-session checkpoint restore is explicit, reviewed and separate. Never roll back an already accepted local edit silently. Stop and network loss never stop the local engine or change its gain. Reconnection after loss requires valid session, fresh state and no replay; revocation never reconnects.

## Copy and visual acceptance

User-facing dialogs contain only a short title, one necessary sentence, and clear action buttons. Show name, code, full-mixer scope and the ability to stop; avoid engineering jargon and duplicate text. Put diagnostics and change history behind optional details, never a wall of text. Use original opaque tethered robot bubble with readable text, brushed graphite, original hardware keycap and actual mixer deck assets. All statuses derive from accepted state. Connected/temporarily disconnected/ended toolbar strip is persistent and compact, not a blocking modal. Only the helper join and owner approval are needed; no confirmation for each mixer adjustment. Actual mobile hit targets and deck rendering must be optimized during implementation, not assumed from static mockups.

## Stable modeless presentation (no flicker)

`src/native_mixer/NativeAuxiliaryWindow.h` already owns a reusable modeless
DocumentWindow: `present()` also attaches/places/raises the peer;
`hide()` calls `panel.reset()`. Neither is a status-refresh API. ArSonLink
must lazily create one retained owner window and one retained panel/control
tree. A user opens or closes that view explicitly; recurring transport,
helper, meter, or accepted-state notifications never call present(), toFront(),
setVisible(), reset(), setContentComponent(), resize/recentre or rebuild the
tree. An unsuccessful synchronous present resets only its view visibility so
a later explicit click can retry. The session controller lives outside the
panel; the panel reset/hide only releases view resources and observation, not
the live grant, transport, accepted mixer or assistant. Existing toolbar
status/Stop remains reachable even when the panel is hidden.

`engine/remote/HelpPresentation.h` is a pure message-thread presentation
reducer (draft source, **not yet connected to JUCE**). The canonical owner
creates a nonzero monotonic session generation; within each session its
accepted visible-status revision increases. Only the explicit, owner-created
new-session event starts a new invitation. Ignore stale, duplicate or
wrong-session results. Do not drive appearance from packet arrival,
heartbeat time, meter frame, a worker's tentative connection or repeated
successful ACKs. An increasing status revision with identical semantic
appearance is consumed without paint. New phases are stable
inviting/awaiting approval/connecting/active/disconnected/reconnecting/
ending/terminal. Coalescing may skip short intermediate states; a genuine
persistent disconnection appears in the existing panel/toolbar, without
closing/reopening it. Ending cannot return to active; a terminal session
keeps its generation tombstone, and can accept only same-terminal later
accepted detail receipts (e.g. successful save) without restoring control.
The next session is a fresh explicit higher generation, never a late
callback.

The UI thread pumps a single pending latest accepted status snapshot within a
session; owner-created begin/ending/terminal and Stop commands are lifecycle
boundaries, not events to overwrite across session generations. It requests dirty subregions no more often than every 50 ms (20 Hz), not a
worker-posted callback for each update. Repeated identical metadata and
zero-net-change bursts trigger no invalidation; detail-only changes do not
invalidate the toolbar. Meter rendering remains on the existing independent
meter cadence and only for its existing cells. Long history uses the
existing bounded detail model and optional expanded view, not ever-growing
layout or narration. Reuse the existing AssistantSpeechQueue semantics for
one meaningful announcement per accepted phase and no repeated "ready"
bubbles. No per-frame shadow recomputation/full panel relayout. A view that
was hidden reads the latest accepted model on explicit open; no catch-up
animation or replay of missed UI events.

X is a local view action; **Akhiri bantuan** is a separate typed local Stop
ticket. Stop revokes the grant through the existing CONTROL owner first,
does not wait for a network ACK/close handshake, and never displays terminal
success until the owner publishes accepted ending/terminal state. Pending
feedback is distinct; duplicate Stop clicks are coalesced to one ticket,
and an exact local pre-dispatch failure permits another explicit click.
A delayed failure for an old ticket never clears a current one. No popup
modal, no synchronous transport I/O, no lock/wait/allocations in the audio
callback. UI cadence is only presentation throttling; authorization,
revoke and native audio recovery do not wait for it.

Targeted compile-time contract:
`c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsyntax-only tests/remote_help_presentation_test.cpp`.
Actual visual proof still requires Windows native view integration and
interaction tests: repeated status/heartbeat/meter burst, sustained
disconnect/reconnect, rapid close/reopen, moving/resizing the visible
owned peer, revoke during disconnect and late results. Assert one peer,
one control tree, stable window bounds/focus, no layout churn or duplicate
bubble, bounded region repaint and unchanged mixer callback/continuity.
Do not claim visual or physical acceptance from this pure reducer.

## Trust and transport

For internet help, choose a dedicated native client initially if simpler, plus a trusted HTTPS browser client after hosting qualification. Never use plain local HTTP with a PIN, public listening sockets, unrestricted remote desktop or reverse shell. No OS/filesystem control, file transfer, arbitrary plugin install/scripts, browser history, mic audio, or audio recording. Existing local browser and mixer do not become an exposed desktop feed.

Use audited WebRTC DataChannel + encrypted signaling with authenticated per-session ephemeral identity (or a vetted equivalent authenticated encrypted protocol). Bind the high-entropy (>=128-bit) one-time invite token and negotiated peer fingerprint to the owner approval. Short numeric code is a rendezvous alias, not an encryption key: strict expiration and per-code/service rate limits, no enumeration, no permanent user/device ID in links. Never write secrets into URL logs, analytics, or chat exports. If direct ICE is unavailable, use authenticated, short-lived TURN credentials and encrypted relay; no router configuration. Internet signaling/relay infrastructure, operator/privacy/security review and operating costs remain a distinct future milestone, not shipped by this document.

Only local mixer configuration and graph-validated meters are transmitted, not PCM. Optional remote audio audition would be a separate expressly enabled, visible feature and separate audio transport/privacy review; do not silently capture microphone/music or equate meter movement with listener hearing.

Use a scoped control-session lease, stable ChannelId/EdgeId/parameter IDs, session+request revision, bounded reliable commands and coalesced continuous controls, actual terminal ACK/readback. The single JUCE message-thread control owner remains decisive, same as R0. Never write audio graph from socket callback. Add hardware/FX operations only through their normal typed, qualified command paths, no raw shell, vendor dialog automation, raw global engine API or blanket reset. Device change uses existing route transaction/recovery and local fallback, preserving graph and continuity; MAIN controls and physical I/O are intentionally not implemented by R0, but are mandatory in the **final FullMixerSupport** scope and must be integrated through the same qualified canonical paths; no per-operation permission checks beyond the session-wide role, native capability and state correctness. Do not advertise full coverage until implemented/tested. Protect local recording or active streaming through normal transitions, not modal blocks. Monitor scope remains separate and cannot modify other's output.

## Engineering sequence

- R1 LAN host-side scoped typed adapter + actual accepted ACK, bounded projection. One control-only phone/laptop, no public listener. Existing R0 policy stays conservative.
- R2 remote UI using same approved mixer identity. Read-only and basic mix over authenticated private connection; compact native panels, clear touch targets, V51 actual meter cells, Doto only where existing display uses it. Validate physical local audio at idle, drag bursts, disconnect, revoke.
- R3 extend to approved typed device/routing/FX actions, pre-session snapshot, active status, optional safe restore. Complete the FullMixerSupport canonical surface without separate approval pop-ups. Revoke before async commit, let already committed native transition settle safely, and preserve local audio continuity; use existing route recovery rather than a remote-specific fallback. Complete actual troubleshooting scenarios (missing device, wrong output, no mic signal, wrong FX order) using existing recovery. Do not claim whole mixer until capabilities match.
- R4 internet Remote Help with trusted signaling and relay, NAT traversal, threat model and service budget, least privileges, rate/size bounds and peer identity, two separate networks and one novice workflow. No new RT audio latency; measure callback load and drops while controlling. Do not hold existing standard CEF release for this feature.

Acceptance: invitation single-use and expiry; owner decline never enables writes; readonly cannot mutate; helper and owner see the same accepted values; local user cannot be locked out; stop revokes instantly; stale/replayed/oversize/disallowed intents denied; network loss/slow client never blocks audio; snapshot restore is explicit and preserves intervening local edits; no false save/status; local gesture begin/end invalidates stale remote intents only for its target; no remote thread blocks the message or audio owner; no unrequested desktop/audio sharing; correct novice language, readable and compact UI. Actual Figma screen remains reference design, not runtime test.

## Primary benchmarks

- [Microsoft Quick Assist](https://support.microsoft.com/en-gb/windows/apps/solve-pc-problems-remotely-using-quick-assist): short join code, explicit allow, control request and obvious stop. Adapt scope to mixer only rather than copying broad desktop control.
- [Soundcraft Ui Series](https://www.soundcraft.com/en-US/product_families/ui-series): mobile/browser control with a familiar mixer surface.
- [Allen & Heath SQ+ permissions](https://support.allen-heath.com/hc/en-gb/articles/46600653572625-SQ-Setup): roles and specific parameter/control permissions.
- [Allen & Heath Qu-You](https://support.allen-heath.com/hc/en-gb/articles/4402946307089-Qu-Classic-What-is-Qu-You): separate monitor-only scope, not remote audio.
- [GP Mix changelog](https://gassanov.id/changelog): Indonesian mixer remote help and control benchmark.
- [WebRTC peer connections](https://webrtc.org/getting-started/peer-connections) and [TURN](https://webrtc.org/getting-started/turn-server): authenticated session design requires signaling and relay fallback in real Internet networks. [OWASP WebSocket security](https://cheatsheetseries.owasp.org/cheatsheets/WebSocket_Security_Cheat_Sheet.html): bounded payloads, authorization and monitoring principles.
