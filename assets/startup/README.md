# Cinematic startup background

The embedded JPEG is original ArSonMix artwork, rendered from the geometry in
[`render_background.py`](render_background.py). It contains no external photo,
texture, font or logo. The artwork and its editable generator are distributed
under the repository's AGPL-3.0-only license. The official product PNG remains
a separate embedded asset.

Run `python assets/startup/render_background.py` with Pillow installed to render
the 384 × 216 JPEG. The renderer bakes the lighting, vignette and blur offline.

Windows acceptance: cold/warm first paint, opaque full HWND guard, logo clarity, aspect crop and centering at 100/125/150/200% DPI, correct actual startup stages, ready/error dismissal, baseline time-to-first-paint/time-to-ready. Source contracts are not runtime timing or screenshot evidence.

## Aurora V3 — Chromium signature (candidate)

[Figma assembled design](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=477-10543), [wordmark raster master](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=480-10542). Original photographic circular chassis and raised italic chromium ArSonMix wordmark are combined in `aurora-v3-chassis.png` (360x360 RGBA). The separate `aurora-wordmark-chromium.png` (768x256 RGBA) is available for future high-DPI composition. `aurora-fader-silver.png` is byte-identical to `web/assets/faders/FADER-ARI-SILVER.png`. The native candidate uses canonical V51 cached PortraitLedPainter and LaneState for full-cell peak hold/release; decorative synthetic envelope and 4.8-second cap motion, no signal or readiness inference. The standalone SVG has a simplified meter animation. No extra text, no rotating ring; unchanged installed application icon. Retain actual startup checkpoint diagnostics, bounded opaque fallback and handoff. Windows native compile, DPI, transparency and physical verification remain pending.
