# FORGE V6.5 — native field slice

Owner-approved Figma baseline: https://www.figma.com/design/DIBpTGIvpypqyxpEDNCKZ8?node-id=27-1886 (1320 × 880). Amp 27:1579, cabinet 27:2208. Native JUCE editor only; existing guitar PCM graph/host lease unchanged.

18 original independent PNG assets are committed, not temporary Figma URLs. Four static device faceplates (with fixed engraved legends, scales and contact shadows) exclude all live caps, pointers, stomp/LED and rocker. Figma export staging nodes 92:5474, 92:5522, 92:5548, 92:5570; controls 94:5474–94:5491. Chassis, deck, stage and physical cable are separate art layers. Legacy fallback retained for non-embedded test targets. V6.5 assets are independent from the prior 12-file artist-source validator; no weakening of the old gate.

Scope: two simultaneous pedal controls, amp gain/tone/master, cabinet, four module toggles, A/B/presets and observed PCM meters. LED follows accepted processor state; pointer follows coalesced user intent; presses do not move washer hitbox. Expansion concepts remain unimplemented; tabs are descriptive, not functional effect selectors. No claim of full Figma catalog parity. No new DSP or WebView. Qualification required: actual Windows compile, portable exact SHA, native screen/gesture inspection (including DPI), real Hi-Z guitar listening. No claim of PASS before evidence.

Mechanical state compositor always draws a single fixed base photo and clips the alternate state to the moving centre, preserving mounting washer/bezel outer pixels and geometry even if the source PNGs differ optically. The source test runs in the existing Guitar FX path-scoped lane. Native interaction/render evidence remains required.
