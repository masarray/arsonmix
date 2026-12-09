# Cinematic startup background

The embedded JPEG is original ArSonMix artwork, rendered from the geometry in
[`render_background.py`](render_background.py). It contains no external photo,
texture, font or logo. The artwork and its editable generator are distributed
under the repository's AGPL-3.0-only license. The official product PNG remains
a separate embedded asset.

Run `python assets/startup/render_background.py` with Pillow installed to render
the 384 × 216 JPEG. The renderer bakes the lighting, vignette and blur offline.

Windows acceptance: cold/warm first paint, opaque full HWND guard, logo clarity, aspect crop and centering at 100/125/150/200% DPI, correct actual startup stages, ready/error dismissal, baseline time-to-first-paint/time-to-ready. Source contracts are not runtime timing or screenshot evidence.

## Aurora V4 — compact polished living mixer (candidate)

[Figma assembled design and motion](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=477-10543). The 360-unit editable master uses a 168x56 wordmark at (96,244), giving a conservative 8.5-unit clearance to the 155-radius rim. Obsolete V1, hidden plain text and redundant generated source frames were removed; active image fills and other mixer designs were preserved. The runtime export is 320x320 RGBA, 90,829 bytes, at the stable filename `aurora-v3-chassis.png` (replaced in place, not a second chassis). The standalone transparent wordmark is 384x128 RGBA, 35,874 bytes; it is not embedded in the runtime separately. The original silver fader PNG is byte-identical to the mixer. Total runtime PNGs <100 KiB. The native renderer caches a feathered chrome reflection once, rotates it every 3.2 s using the existing UI timer, and retains V51 peak hold plus 4.8 s decorative motor travel. The SVG is self-contained and has reduced-motion support. No visible status text, no changes to audio or startup checkpoint ownership. Native DPI, Windows transparency and first-frame fallback need physical verification. Figma keyframes for rim and cap are authored; static screenshots do not qualify motion or Windows rendering.
