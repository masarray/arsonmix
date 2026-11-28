# Public website V2 — editorial studio design
Date: 2026-11-29. Scope: public landing, Academy and FX details only.
## Design research
- https://www.apple.com/logic-pro/ : one clear product message and authentic interface visual as focal point.
- https://www.elgato.com/us/en/s/wave-link-app : connect features to practical creator workflows; direct download.
- https://linear.app/ : clean product hierarchy, restrained density and functional illustration.
- https://www.ableton.com/en/live/ : creative benefit-led sections, a learning entry point.
- https://web.dev/articles/animations-guide : restrained transitions, transform/opacity rather than layout animation.
Do not copy assets, branding or marketing text. Existing ArSonMix genuine screenshots remain authoritative.
## Deliverable
Editorial two-column product hero, subtle studio frame, compact accessible navigation including persistent Learn/Help on narrow viewports; real use-case links replace decorative strip. Academy bridge links directly to first mix, signal flow, WIRE and help, with Indonesian entry. Gallery captions outside screenshots. Harmonized dark palette, density, typography, CTA and docs interaction; section sidebar navigation. No new script, framework, media or font. Native scroll and CSS hover, reduced motion respected. No release catalog or native mixer changes.
## Verification
Existing Chromium storefront tests expanded for desktop/mobile narrow viewport navigation, Academy bridge, no-JS paths and screenshots. Existing download, SEO and image provenance contracts preserved. Verify preview visually before claiming design acceptance; CI geometry is not a substitute for human visual review. No field CWV or user conversion claims. Reconcile overlapping #1012 release copy and #1018 screenshot update without overwriting their ownership.

## Product theatre refinement — owner follow-up
The V2 first candidate passed full Chromium; this revision adds a compact editorial headline/benefit row over a full-width real mixer stage (1168px max, at least 1000px image at desktop). Native dialog gives a three-image inspection experience with arrows, Escape, focus return and original-file links. Keep all content crawlable and use real image hrefs when JavaScript is unavailable. One small deferred script, no runtime library. Motion is short and opt-in via prefers-reduced-motion. Apple Logic Pro product imagery, Arturia Analog Lab product storytelling, Linear and web.dev dialog/accessibility guidance were reviewed. New qualification on exact revised head is required; previous V2 passes do not certify this commit. Add hero and Academy screenshot evidence to existing CI artifact.

## Owner visual rejection — Inter / modern web refinement
Owner rejected f8a6121 aesthetics: Inter required and modern web controls. Centered editorial hero, near-neutral graphite, white primary CTA, cyan accent, variable Inter optical sizing, 9px controls and 16px surfaces, less uppercase tiny text, larger hit targets and shared design tokens. Benchmarks Linear, Framer, Arturia and official Inter; web.dev font best practices. Upstream rsms/inter commit 353b61b9f4430d5f420d56605a6e7993e0941470, docs/font-files/InterVariable.woff2, Git blob 5a8d3e72ad7ffb62af3b146e1b1f54ab5813a212 (352240 bytes), identical existing OFL copied. No third-party font request. Tests require actual loaded face and 44px hero CTA. No native GUI change. Do not promote rejected candidate. Visual approval distinct from CI.
