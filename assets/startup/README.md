# Cinematic startup background

The embedded JPEG is original ArSonMix artwork, rendered from the geometry in
[`render_background.py`](render_background.py). It contains no external photo,
texture, font or logo. The artwork and its editable generator are distributed
under the repository's AGPL-3.0-only license. The official product PNG remains
a separate embedded asset.

Run `python assets/startup/render_background.py` with Pillow installed to render
the 384 × 216 JPEG. The renderer bakes the lighting, vignette and blur offline.

Windows acceptance: cold/warm first paint, opaque full HWND guard, logo clarity, aspect crop and centering at 100/125/150/200% DPI, correct actual startup stages, ready/error dismissal, baseline time-to-first-paint/time-to-ready. Source contracts are not runtime timing or screenshot evidence.

## Aurora circular startup V1 (candidate)

[Editable Figma visual study](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=473-10576) uses an optional simplified vector emblem; the native candidate and [standalone animated SVG](arsonmix-aurora-loading.svg) deliberately retain the approved product PNG. The SVG is a self-contained design preview, not a second product GUI. Outside the 360×360 circular shell is alpha-transparent. The animation has no fake percent or artificial startup delay; native status comes from the existing SplashProgress checkpoints. The original JPEG is retained for compatibility.

Native prototype: a transparent splash masks the mixer peer via alpha during WebView warmup. If the GUI handshake is still absent after 2.5 seconds, restore the previous full-window opaque cover before unmasking the mixer. On actual handoff/error restore mixer alpha before splash destruction. This is a candidate pending Windows layered-peer/WebView2 validation. Do not merge or distribute based on source inspection alone. Acceptance: 100/125/150/200% DPI, cold/warm launch, no white frame, uninterrupted animation whenever message thread is available, actual handshake, timeout/error dismissal, fallback, no lingering topmost peer, no startup latency regression. No change to audio, routing or VST processing.
