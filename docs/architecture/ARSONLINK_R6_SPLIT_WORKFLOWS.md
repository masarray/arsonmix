# ArSonLink: friend support and Remote HP (R6, owner correction)

**Scope:** two distinct user workflows in the same Remote top tab. The prior R5 QR-for-support UI is superseded; R4 canonical CONTROL owner, typed gateways, modeless presentation and local audio continuity remain. No public Internet service or mobile availability claim until actual end-to-end qualification. Private LAN developer FIELD can exercise the separate native Android controller; physical HP/PC test is pending.

## User workflow and trust

| Bantuan teman | Remote HP |
| --- | --- |
| Owner opens a temporary help session, gets actual session ID and one-time password; copy both. Friend pastes/enters ID/password, selects Hubungkan; owner confirms once and can stop anytime. | Owner opens separate mobile pairing. Scan one-use QR in ArSonPlay/real control-only client, approve specific phone, use fader/pan/mute. Separate stop/revoke, no support credential or I/O/FX admin. |
| Final goal: familiar short code, full supported mixer control, remote Internet. | Local own-device controller; native app install, no Internet/account. Future browser/no-install path only with trusted HTTPS and authenticated WebRTC DataChannel. |
| Interim LAN stage: actual 10-char Crockford ID and 26-char password (copy both). | QR only active when actual phone parser, pinned TLS and authenticated role-specific host/client control are proven. No dummy QR or fake Web link. |

References: [UltraViewer official FAQ](https://www.ultraviewer.net/id/faq.html), [Allen & Heath Qu App Control](https://support.allen-heath.com/hc/en-gb/articles/48350633516177-Qu-App-Control), [Yamaha DM3 StageMix guide](https://data.yamaha.com/files/download/other_assets/3/1396883/DM3_StageMix_UG_En_C0.pdf), [original R0 scope](ARSONLINK_R0_LAN_REMOTE.md). Editable Figma [support](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1329-1151) and [HP](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1329-1588) are proposals, not active credentials.

## Native LAN support first (no infrastructure)

A 10-character canonical Crockford Base32 ID encodes exactly 48 public bits (private IPv4 + ephemeral server TCP port). It resolves only on the reachable private LAN, is not a globally registered identity, does not expose a password, and avoids UDP discovery collisions, broadcast overhead, or manual router configuration. Reject non-private/zero/invalid addresses, ambiguous encodings, reserved padding and invalid ports; normalize grouped lowercase paste. A 26-character Base32 password carries the full 128-bit CSPRNG secret. Copy both as text `ID: ...\nPassword: ...` for private sharing; support exact clipboard paste/manual entry. Password not sent as application data nor logged. Display only while session inviting; clear owner/helper UI on revoke/consent/expiry and erase native secret when no longer needed.

Authenticate using OpenSSL TLS 1.3 external PSK-DHE, no 0-RTT or certificate fallback. Domain/version/role and exact session ID bind PSK identity; reject unexpected identity and missing proof, verify negotiated PSK and forward-secret DHE. Credentials are one use, two minute invitation, bounded failed attempts, close listener after first authenticated peer, no reconnect replay. Only after actual handshake show owner consent, bind grant to canonical workspace and exact allowed targets. Stop synchronously revokes lease before feedback, then asynchronous connection shutdown; local audio never waits. Existing `LanTransport`, `NativeRemoteHelpHost`, typed gateway and helper deck remain source owners.

The PSK is high entropy intentionally. [RFC9257](https://www.rfc-editor.org/rfc/rfc9257.html) cautions about offline dictionary attacks on low-entropy PSK handshake binders. Do not convert this into a six-digit PSK.

## Short/password and Internet roadmap (separate milestone)

A real service registers an ephemeral cryptographically random public rendezvous ID via trusted HTTPS, keeps expiring bounded connection slots, proxies only opaque encrypted transport using existing relay prototype's nested TLS concept. Both desktop endpoints establish outbound connections; no incoming router ports, OS screen capture, files, credentials or generic commands. Service deployment, domain, funding and operational monitoring are separate authorized work; do not advertise online availability before qualification.

Use audited PAKE implementation with transcript and channel binding before enabling short user-entered password. Target 8 digits, CSPRNG, time limit, one authenticated session and 3 failed attempts per invitation (not IP-only rate limit). Exact client/server identity, role, protocol, session ID and TLS exporter context must bind both confirmations; reject mismatched/replayed/downgraded transcript, never accept native operations before key confirmation or local consent. Exchange authenticated ephemeral TLS identity within PAKE over relay (or derive a high-entropy PSK for nested TLS1.3 DHE). The relay does not learn password or see mixer plaintext.

Candidates:
- [Meta opaque-ke](https://github.com/meta/opaque-ke), RFC9807 OPAQUE, MIT/Apache-2.0, historical [NCC review](https://www.nccgroup.com/research/public-report-whatsapp-opaque-ke-cryptographic-implementation-review/) on 0.5→1.2 line. Stable 4.0.1 protocol matches RFC9807, but upstream newest prerelease moves away from crypto-bigint dependency affected by [RUSTSEC-2026-0387](https://rustsec.org/advisories/RUSTSEC-2026-0387.html). Do not claim current stable audited-safe because an earlier version was reviewed. Qualify exact patched dependency graph and protocol before adding only a small native FFI static library. OPAQUE requires registration; for one-time code generate fresh local owner setup+registration in memory, no persistent password DB or server registration secret. Keep code on owner only.
- [Android wireless ADB pairing](https://android.googlesource.com/platform/packages/modules/adb/+/refs/heads/main/pairing_connection/pairing_connection.cpp) is deployed SPAKE2 plus TLS exporter binding; [pairing_auth](https://android.googlesource.com/platform/packages/modules/adb/+/refs/heads/main/pairing_auth/pairing_auth.cpp) uses BoringSSL. Reuse audited/deployed implementation approach rather than handwrite elliptic-curve operations; check BoringSSL license and isolated symbol namespace/build against OpenSSL dependency. Do not transplant OS debug protocol or authentication bypass.
- RustCrypto SPAKE2 README explicitly states no independent audit; unsuitable as an unreviewed production security dependency. [RFC9382](https://www.rfc-editor.org/rfc/rfc9382.html), [RFC9807](https://www.rfc-editor.org/rfc/rfc9807.html).

## Remote HP distinct transport

Use `arsonremote://private-ip:port/v1#64-hex-cert-DER-SHA256:32-hex-random-token` as *native scanner input only*, never public browser URL. Type-specific phone role marker, TLS1.3 cert SHA256 pin, one-use token and local consent. Separate PC host session mode chooses phone policy before any wire request; only scoped known channel fader/pan/mute (initial slice), no MAIN/solo/send topology, FX/device/roster or arbitrary action. The native host advertises only actual admitted operations; never rely on client buttons for authorization. No credential cross-use; no server listener until owner starts the supported workflow.

ArSonPlay Android dedicated, non-exported controller UI and QR scanner (and bounded manual paste), no local DSP capture/audio mutation, one network worker, typed accepted JSON snapshots and terminal ACK + accepted readback. Existing R4 graph remains sole truth. On exit/Stop/network failure revoke or disconnect without stopping PC or mobile mixer. HP mode stays unavailable until actual host + scanner/controller verified; no stub QR.

Original R0 explicitly recommends installed native no-account client first, and describes trusted HTTPS+WebRTC browser path later. Do not accept plaintext LAN HTTP or self-signed browser warnings. Real browser version needs trusted public HTTPS and authenticated signaling with data-channel-only peer fingerprint binding; no microphone/media capture.

## Acceptance

- Both context tabs present and localized, no support QR, exact copy/paste both fields, real ID/password roundtrip, only private bind, wrong password/role/malformed ID/replay rejected, no fallback.
- Actual scoped native raster at 1078×890 and 760×620, no overlap, no raw credentials in retained/public artifacts; inspect exact user-facing strings. Mobile disabled until actual client.
- Canonical owner accepted request/terminal receipts, local gesture priority per target, no network work/lock/allocation in audio callback, no stream/device restart for pairing/disconnect.
- Mobile and Internet physical tests separate. No claim of public or full support scope until real coverage and field acceptance.

## Developer evidence (2026-12-24 WIB)

- Desktop exact `07e72a97`: scoped TLS, PSK-DHE, phone role, typed host adapters, native dual-mode UI and actual phone QR decode at both 1078×890 and 760×620 [GREEN](https://github.com/masarray/arsonmix/actions/runs/51449436342). Published screenshots use a synthetic QR; actual private pairing QR images were decoded and deleted in CI, and support password masked.
- ArSonPlay exact `88d1e37f`: private side-by-side Android control-only FIELD [GREEN compile/QR/TLS/ACK/readback](https://github.com/masarray/arsonplay/actions/runs/51448834446) · [APK](https://github.com/masarray/arsonplay/actions/runs/51448834446/artifacts/17712810366). App ID `com.arsonplay.mixer.remote.field`, exact APK SHA256 `306ae29ae088b65121f718c748b7bbea30a8120655a365b52d05ccba5595a790`. No public Play release. Test only against matching desktop private FIELD.
- Native QR invitation is generated only on actual private LAN address (not loopback); phone controls only scoped fader, pan, mute, owner approval and Stop; no SUPPORT credential cross-use. Neither actual physical phone camera nor real two-device network/audio acceptance has been claimed.
