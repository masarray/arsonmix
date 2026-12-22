# Brave Standard port boundary

Status: source audit and one regular-Watch compatibility fix; not equivalent to Brave Shields and not a live YouTube result.

| Layer | Brave upstream | ArSonMix BrowserRuntime |
| --- | --- | --- |
| Matching | Brave's [Rust engine](https://github.com/brave/adblock-rust) supports network rules, cosmetic filtering and scriptlets | Uses adblock-rust 0.13.7; build.rs explicitly serializes NetworkOnly; Standard broker admits script/image GET and third-party stylesheet/font/XHR/ping GET |
| Rules and updates | [Default lists](https://github.com/brave/adblock-lists/blob/master/README.md) combine EasyList, EasyPrivacy, uBlock Origin and Brave additions; [catalog and resources](https://github.com/brave/adblock-resources) carry per-list first-party policy, resources and independently delivered components | Bundles one pinned EasyList snapshot; no list components/updates or generic scriptlet resources |
| Renderer | [Brave renderer integration](https://github.com/brave/brave-core/blob/master/components/cosmetic_filters/renderer/cosmetic_filters_js_handler.cc) receives page-specific filter data and renderer resources | Static top-level Watch compatibility script through CEF DevTools registration; registered is not proof the current document executed it |

## Migration

1. Retain standalone CEF and the existing mixer PCM ingress. Do not copy Chromium/Brave browser code wholesale or replace CEF with an unsupported in-process browser embedding. Pull upstream manifests and independently pinned rule/resource snapshots with their notices, verify provenance and compatibility, keep last-known-good snapshots, and precompile off the audio/GUI paths. Treat filter inputs as data: the component update path must not introduce arbitrary downloaded JavaScript.
2. Add an explicit BrowserRuntime-owned renderer adapter for the verified Standard subset. Isolate Standard from any aggressive behavior; honor per-site exceptions and first-party rules only when admitted by the selected list policy. Apply approved scriptlets before page scripts with opt-out and renderer restart/navigation correctness. Start with bounded, origin/recipe-scoped scriptlets rather than enabling arbitrary upstream scriptlets wholesale. Do not infer access by host substring or cancel streams based on a player URL.
3. Add a **per-document diagnostic receipt** for request policy, script present, supported Watch envelope observed, and ad descriptors removed. Report counts/booleans only on demand; do not include URLs, keys, cookies, payloads or account data in the diagnostic. Registration, receipt, match, and observed playback are four distinct signals. This deliberately belongs in the broker/renderer, not the mixer callback.
4. Qualify a BrowserRuntime build separately when possible; do not rebuild an unchanged mixer for each rule change. No DRM/access-control, media URL/manifest, identity, header spoofing, or forced seek/skip hooks. Ordinary site audio and PCM continuity take priority over hiding an ad if scope is ambiguous.

## Acceptance for ordinary YouTube Watch

- Use the same public watch URLs, Windows/network region and comparable signed-out fresh profiles; compare ArSonMix Block ads OFF, ON and Brave Standard. Include regular monetized videos allowing mid-rolls. Repeat cold navigation and in-page playback. Record **pre-roll** and **mid-roll** separately and whether main video and mixer PCM continue.
- Missing ads in OFF are an inconclusive control, not a pass. A source fixture, script registration or successful CEF build cannot establish live coverage.
- The late initial-object patch handles one positive Watch shape. It does not remove an already playing ad and does not identify the mechanism behind the reported mid-rolls. Do not claim '100% ad-free' from it.

## Document-profile development lane

The native library can compile a local, reviewed set of preprocessed component lists and an upstream-format resource registry into a separate document engine using `ARMIX_BRAVE_DOCUMENT_PROFILE`. Use only independently pinned, reviewed inputs; schema 2 requires a SHA-256 pin for each sibling asset and an explicit permission mask per component. Set `ARMIX_BRAVE_DOCUMENT_PROFILE_SHA256` from the independently reviewed manifest digest. The verifier returns the same bytes that Rust compiles, rather than letting Rust reopen mutable inputs. The fixture and its pins are in source control; no production assets are enabled by the workflow. The CI fixture is synthetic, not a shippable component; the default runtime build does not set this variable. The upstream resources and production manifest are not bundled by this change.

The C ABI returns bounded document data for an explicitly enabled, valid web URL, without evaluating it. It loads off the audio and browser UI threads; the existing network engine and playback path do not consume the document engine. The CEF renderer still needs an authenticated browser-owned origin/navigation handoff and a vetted and tested application path. First-party network policy, per-site state, and actual origin/renderer qualification are not supplied by this lane. Do not label this a Brave-compatible binary.

## CEF document CSS qualification

`ARMIX_BROWSER_DOCUMENT_FILTER=ON` opts the broker into the candidate alongside a Rust library compiled with the reviewed profile. The default remains off. Renderer main-frame contexts request actions from the browser; responses are scoped by exact URL and context nonce. Explicit Off invalidates in-flight responses and removes only the stylesheet installed by the candidate. Static selectors, bounded generic class/ID queries and reversible literal procedural rules cross exact-URL/nonce IPC. The broker owns generichide and exception admission. No upstream executable scriptlets cross this asynchronous CSS path. It is not equivalent to Brave's dedicated isolated world or general procedural interpreter; no audio changes. The asynchronous CSS exchange does not establish pre-page scriptlet ordering. The standalone stylesheet fixture is not a Windows CEF, YouTube playback, or Shields parity receipt.

### Reviewed upstream component intake

Use the [official Brave packager](https://github.com/brave/brave-core-crx-packager/blob/master/scripts/generateAdBlockRustDataFiles.js) output, not fresh copies of URL source text. Its preprocessing, list mirror, and resource assembly are material to the final data. Offline `stage_packaged_brave_profile.py` stages those bytes using a separately reviewed lock that names the pinned catalog, packager/mirror commits, and per-component version and digest. It preserves list permission masks and records first-party metadata without making network decisions based on it. The lock is not generated from a runtime download or validated as a CRX signature by this tool. Production distribution and component provenance review remain separate.

### Standard network interpretation

The candidate splits reviewed lists using their upstream first-party classification, matching the default/additional distinction in [Brave's wrapper](https://github.com/brave/brave-core/blob/master/components/brave_shields/core/browser/ad_block_engine_wrapper.cc). In Standard, first-party default-engine blocks are suppressed but default-engine exceptions still participate; additional-engine matches are evaluated independently. The CEF opt-in path uses these verdicts only when a fully classified snapshot is loaded. The pinned official-input qualification explicitly requires both classified network engines to load, separately from document CSS readiness; it never treats the fallback EasyList engine as Standard. The extended Standard adapter applies the same classified matcher to third-party stylesheet, font, XHR and ping GET requests. First-party new classes, media, navigations and POST remain untouched; legacy EasyList scope is unchanged. Reviewed exact official script/CSS/image no-op stubs are served at the original URL with normal browser CORS. Other replacements and media are excluded. Explicit typed-navigation removeparam preserves protected/unknown keys. Periodic updater and general scriptlets are not shipped.

