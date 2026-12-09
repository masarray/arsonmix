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

### V4.1 readiness dissolve

Normal stage 2 presents the mixer immediately, then fades the independent non-interactive splash from full opacity to zero over 240 ms (smoothstep, monotonic elapsed time, 60 Hz exit timer). No extra asset, artificial loading delay, audio-thread work or deferred mixer readiness. At zero opacity the timer stops, the peer hides, and the application owner destroys the splash. Errors, updater probes and platforms without supported transparency retain immediate dismissal. Duplicate readiness cannot restart the fade. [Figma reference](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=477-10543) has a 240 ms dissolve navigation to the existing mixer, triggered by a click as simulated readiness only; the native runtime is event-driven. Native desktop alpha, focus/click-through and actual motion remain Windows acceptance items.

### V4.2 timing and motion efficiency

Normal transparent splash is visible for a target minimum 1000 ms from the first observed paint, including the existing 240 ms fade. Fade begins at max(actual ready time, first paint + 760 ms); if first paint is missing, the cosmetic interval is bounded from readiness. Mixer presentation and GUI_READY reporting remain immediate. The full-window emergency opaque cover, unsupported alpha and error/probe paths dismiss immediately rather than extending an obstruction. A late warmup cannot mask an already ready mixer. The shine cache is now 200×48 ARGB instead of 360×360 (92.6% fewer source pixels), retaining the original rotation center and stroke padding. Fader uses floating-point placement; the synthetic envelope uses multiplies in place of a generic power call. Loading remains 30 Hz, ready tail and dissolve 60 Hz, elapsed-time driven. No extra asset or audio work. Native Windows actual animation, timing and CPU measurements remain physical validation, not claims inferred from source.

### Field regression: full artwork and covered readiness handoff

Preserve Figma 477:10543 and the exact existing PNGs. The reported Windows frame showed LED-only artwork on the full dark cover. Software-backed decoded images, a software-backed rim cache and the pinned JUCE Windows Software Renderer are selected only for the splash peer. Force the first pending paint before starting expensive initialization. Begin the full mixer cover before the first visible WebView tick; never use alpha-zero or a 2.5 s cosmetic reveal. After the initial authoritative session/status snapshot, native requests a double-rAF WebView receipt before normal handoff; existing 25 s recovery limit avoids permanent obstruction. GUI-only updater probe remains invisible and independent. Full-cover dissolve uses the existing 240 ms/1 s timing. Source fixes do not prove desktop rendering; verify real non-probe Windows launch before visual acceptance.

### Owner field correction: circular-only startup, staged mixer compositor

The full-window opaque guard was an incorrect presentation and is removed, not recolored. Preserve the approved 320px circular software-rendered peer, RGBA artwork, 60 Hz animation, first-paint minimum and 240ms dissolve. If per-pixel alpha is unsupported, omit the cosmetic splash. ConsoleWindow stages the HWND before setVisible(true): Win32 DWMWA_CLOAK (DWM still composes the window), with same-size offscreen parking beyond all display bounds if unavailable. Do not minimize or alpha-zero the mixer. On actual authenticated initial snapshot/double-rAF receipt, restore original geometry and uncloak once, then dissolve only the circular splash. Failed/timeout readiness dismisses splash and opens recovery, never upgrades a timeout to stage 2. References: https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute ; https://learn.microsoft.com/en-us/microsoft-edge/webview2/reference/win32/icorewebview2controller ; https://devblogs.microsoft.com/visualstudio/behind-the-scenes-the-splash-screen/ . DWM composition is documented; actual WebView2 readiness while cloaked and absence of visible desktop rectangle require Windows runtime verification. No artwork/DSP/browser changes.
