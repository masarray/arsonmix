# Browser network privacy qualification

Scope: standalone opt-in filter for a small set of documented display-ad HTTPS request endpoints. The existing Browser status reports **network only** and real cancellation count when supported. User preference is honored at launch without waiting on a remote list. It does not hide page content, mutate URLs or replies, block media or downloads, use CDP, alter playback, hook the renderer, or ship any rules/assets from previous Releases. It does not implement Brave Shields, generic Beta.9 filtering, or YouTube in-player ad removal. Standard runtime is still the default.

## Source and custody

- Source is the reviewable C++ policy `tools/browser-source-probe/network_privacy_policy.h` and the small IO-thread adapter in `cef_workspace_win.cpp`. Rule sources are operator documentation linked in the header; no mutable feeds, old binaries, external static libs, dynamic rules, renderer scriptlets, or new runtime dependencies.
- Reference API: [CEF 156 resource request handler](https://cef-builds.spotifycdn.com/docs/156.0/classCefResourceRequestHandler.html). The callback returns the normal `RV_CONTINUE` or `RV_CANCEL` result. Resource types are capped to script/image/XHR, with GET and no Range request. No app callback or audio FIFO is involved.
- Qualification only: compile the approved .149 standard CEF profile with `ARMIX_BROWSER_NETWORK_PRIVACY=ON` and no former filter/document/Shields or prearm flags. Do not republish or use a binary from a withdrawn release. A source change does not constitute incident clearance.
- Independent source/build-input review, exact binaries plus archive inventory/signed provenance, and normal protected Windows Security validation of those exact artifacts must precede distribution. No exception or exposure of an unverified binary.

## Test boundary

`c++ -std=c++20 -Wall -Wextra -Werror -fsyntax-only tests/browser_network_privacy_policy_test.cpp`

Native qualification still required: with Play active, confirm a real CEF fixture request to the allowed test ad endpoint hits cancellation (and receipt increments), ordinary cross-origin resources/media/navigation and local fixture audio continue, preference OFF allows the same request, preferences persist through restart, and YouTube/Spotify playback still works. Use a local fixture for deterministic assertions, not public ad counts. Beta.9 in-player ad filtering parity is not an acceptance claim.

## Optional maintained data for broader qualification

[AdAway hosts source](https://github.com/AdAway/adaway.github.io/blob/40757f166b5d1534e67400b5b93f5c822ae84319/hosts.txt), commit `40757f166b5d1534e67400b5b93f5c822ae84319`, 243,397 bytes, SHA-256 `ab12df220d2c20e659b66e65f8a015cb4c6eafa863d7312c605d7efefbe93d55`. [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/). Credits: Kicelo, Dominik Schuermann and [upstream contributors](https://github.com/AdAway/adaway.github.io/commits/40757f166b5d1534e67400b5b93f5c822ae84319/hosts.txt). Include this attribution with any redistribution of the converted data.

Supply the verified local file via `ARMIX_NETWORK_PRIVACY_HOSTS=...`. The generator checks the exact source bytes, admits only loopback-address plus ASCII DNS hostname records, discards localhost, excludes named media-provider families for qualification, and emits a sorted exact-host index (6,525 enabled out of 6,538 distinct input hostnames). This excludes the AdAway data's four named YouTube/Spotify ad/analytics entries until a native playback and compatibility test justifies selectively including any. Entries whose provider ownership is unrelated to their domain name are not classified for protection. The small manually scoped ad-endpoint rules remain separately reviewed.

No build fetch or live update. Unknown frame or main-site context fails open; as a conservative safeguard callers skip hosts sharing the last two DNS labels with either context. This is deliberately coarser than registrable-site comparison (including extra allowances on shared suffixes such as `co.uk`). Related-party/multi-domain ownership, all media service behavior, and server-inserted ads cannot be inferred from a hosts list.

Native smoke: `browser-network-privacy-qualification.yml` builds this independent branch on a disposable Windows runner, using the exact CEF SDK and exact AdAway source. All fixture connections resolve to a loopback HTTP server using reserved test-domain names. A separately compiled fixture broker admits the exact reserved test request on port 18080 only; standard product target remains HTTPS-only. No certificate trust changes. No sandbox/certificate override flags, runtime artifact upload, release action, or old filter binary. The ordinary test site and ad endpoint produce actual page pixels, the mailbox counter proves cancellation, and synthetic Browser + mixer MIC PCM are observed before/during/after ON/OFF. This qualifies CEF request cancellation, mailbox state and simultaneous synthetic mixer/Browser PCM, not live HTTPS provider compatibility or independent security clearance.

CEF 156 [CefFrame](https://cef-builds.spotifycdn.com/docs/156.0/classCefFrame.html) and [CefBrowser](https://cef-builds.spotifycdn.com/docs/156.0/classCefBrowser.html) document browser-process access on any thread unless marked otherwise; the read-only frame URL and main-frame calls have no UI-only annotation. IO thread makes network decisions; the UI thread owns mailbox flags and count publication.
