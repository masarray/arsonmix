# SonKu Flagship V2.1 visual refinement

Owner Figma node 28:3 contains the exact 1486-byte, 18×40 PAN source already embedded as sonku_v12_pan_slider.png (Git blob f9f9699de7fb312b282553d138701017546775bf). Its original Figma image hash is b210ffc209e374c62ace5ff16194ddd0a004af37. No duplicate thumb added. Original V2 slider.png remains a design reference only.

Native Doto TTF: upstream oliverlalan/Doto commit 1c587f2eed62cb257055540ac2a15f356070414f, fonts/ttf/Doto.ttf, Git blob cecf379275ab521274d5fb5e63076ca5518370bf, SIL OFL 1.1 included. The existing WebView WOFF2 is unchanged. Native typeface is loaded once; no OS font install required.

The V2-only renderer centers LED/caption groups, prefilters the original rotary cap to 132×132, uses bounded layered arc strokes and a dot pointer, renders the original PAN thumb at 18×40, and caches three recessed metal/LCD surfaces. No added UI timer, browser, shader, per-frame blur or audio work. Runtime and physical A/B performance must be measured independently. V12 remains unchanged.
