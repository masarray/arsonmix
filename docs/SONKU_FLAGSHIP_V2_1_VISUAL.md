# SonKu Flagship V2.1 visual refinement

Owner Figma node 28:3 contains the exact 1486-byte, 18×40 PAN source already embedded as sonku_v12_pan_slider.png (Git blob f9f9699de7fb312b282553d138701017546775bf). Its original Figma image hash is b210ffc209e374c62ace5ff16194ddd0a004af37. No duplicate thumb added. Original V2 slider.png remains a design reference only.

Native Doto TTF: upstream oliverlalan/Doto commit 1c587f2eed62cb257055540ac2a15f356070414f, fonts/ttf/Doto.ttf, Git blob cecf379275ab521274d5fb5e63076ca5518370bf, SIL OFL 1.1 included. The existing WebView WOFF2 is unchanged. Native typeface is loaded once; no OS font install required.

The V2-only renderer centers LED/caption groups, prefilters the original rotary cap to 132×132, uses bounded layered arc strokes and a dot pointer, renders the original PAN thumb at 18×40, and caches three recessed metal/LCD surfaces. No added UI timer, browser, shader, per-frame blur or audio work. Runtime and physical A/B performance must be measured independently. V12 remains unchanged.

## V2.2 — owner DISTANCE master
Figma Large 24:16 / Small 25:10 synchronized: original 28:3 retained; nine replacement image layers 37:2–37:10 reuse exact image hash. All ten read-back checks pass (dimensions, image hash, optical top offset, sample track-to-thumb alignment within 0.2 logical px). Large 18×40, Small 14.4×32. Active track master #709b9d at 35% opacity. Native rail x=592..868, active range x=593..867, thumb top row+21. JUCE thumb inset compensated by 292×40 component starting at x=584; no endpoint clipping. Bipolar live fill retains zero reference; Figma static sample poses are not authoritative readback. No extra artwork or timer. Historical preview PNGs intentionally unchanged; live Figma is authority for slider update.
