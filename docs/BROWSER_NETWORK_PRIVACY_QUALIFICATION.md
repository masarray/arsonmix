# Browser network privacy qualification

Scope: standalone opt-in filter for a small set of documented display-ad HTTPS request endpoints. The existing Browser status reports **network only** and real cancellation count when supported. User preference is honored at launch without waiting on a remote list. It does not hide page content, mutate URLs or replies, block media or downloads, use CDP, alter playback, hook the renderer, or ship any rules/assets from previous Releases. It does not implement Brave Shields, generic Beta.9 filtering, or YouTube in-player ad removal. Standard runtime is still the default.

## Source and custody

- Source is the reviewable C++ policy `tools/browser-source-probe/network_privacy_policy.h` and the small IO-thread adapter in `cef_workspace_win.cpp`. Rule sources are operator documentation linked in the header; no imported feeds, old binaries, external static libs, dynamic rules, renderer scriptlets, or new runtime dependencies.
- Reference API: [CEF 156 resource request handler](https://cef-builds.spotifycdn.com/docs/156.0/classCefResourceRequestHandler.html). The callback returns the normal `RV_CONTINUE` or `RV_CANCEL` result. Resource types are capped to script/image/XHR, with GET and no Range request. No app callback or audio FIFO is involved.
- Qualification only: compile the approved .149 standard CEF profile with `ARMIX_BROWSER_NETWORK_PRIVACY=ON` and no former filter/document/Shields or prearm flags. Do not republish or use a binary from a withdrawn release. A source change does not constitute incident clearance.
- Independent source/build-input review, exact binaries plus archive inventory/signed provenance, and normal protected Windows Security validation of those exact artifacts must precede distribution. No exception or exposure of an unverified binary.

## Test boundary

`c++ -std=c++20 -Wall -Wextra -Werror -fsyntax-only tests/browser_network_privacy_policy_test.cpp`

Native qualification still required: with Play active, confirm a real CEF fixture request to the allowed test ad endpoint hits cancellation (and receipt increments), ordinary cross-origin resources/media/navigation and local fixture audio continue, preference OFF allows the same request, preferences persist through restart, and YouTube/Spotify playback still works. Use a local fixture for deterministic assertions, not public ad counts. Beta.9 in-player ad filtering parity is not an acceptance claim.
