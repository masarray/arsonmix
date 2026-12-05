# 8D·SonKu — Flagship Titanium V2 (design handoff)

**Scope:** full faceplate visual redesign requested 4 Dec 2026. Design-only milestone, not a compiled or running JUCE renderer. Keep #1048 draft and keep canonical #1034 and mixer #1049 unchanged. No audio algorithm, preset values, schema, parameter owner, build or release change.

## Actual baseline and deliverables

- Inspected actual approved V12 large PNG (900×537) inside artifact 15605180922, not the older marketing image at site/media/fx-editor-8d-sonku.jpg. V12 approved #1047 merge 1d9ab942; current canonical source inspected 128dc54a.
- [Large Figma faceplate](https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=24-16) — 900×537; [Small](https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=25-10) — 720×429.6 logical / 720×430 export. Both rendered and visually inspected. Separate editable controls, reusable 13 raster component surfaces, actual V6 skins, original listener and speaker imported from canonical GitHub PNG bytes (120197 and 141796 bytes).
- [Photographic assets](https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=23-2) and [components](https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=24-2). Two Figma image generations: empty high-end reference chamber, and sheet of independent graphite/rotary/thumb materials. Cropped as separate raster layers, not an entire UI flattened into an image.
- `preview-large.png` and `preview-small.png` are actual Figma renders, review only. `layout.json` gives handoff geometry and bindings, not an executable renderer or DSP configuration.
- WebView uses Segoe UI; unavailable in this Figma session, Inter is a visual substitute. Runtime typography should use existing native family unless separately approved.

## Design strategy

One continuous brushed titanium chassis, compact shared title bar, amber/champagne numeric readouts and state LEDs, subdued cyan active control arcs, photorealistic champagne rotary and graphite thumb. Stage has a newly rendered empty studio backdrop; old blue listener and wood-trim monitor sprites are preserved independently. Keep 16:9 reference camera space (560×315), projection math and 4 rotary controls below. Right: motion and acoustic controls. V6 OFF/Hover have baked bottom shadows; selected and pressed are recessed, no raised housing. No ornamental linework pretending to be material. Functional arcs, fader tracks and labels remain dynamic.

## UX and native contract

| Control | Existing authoritative binding | Interaction |
|---|---|---|
| Preset | existing complete factory scene / CUSTOM | explicit selection + atomic ACK, restore accepted name on reject |
| Orbit / Static | moving | toggle; no optimistic success |
| Direction | clockwise | CW or counter-CW, dynamic caption |
| Stage | startAzimuthDegrees; observed angle; yaw-relative projection | drag L/R, stop motion as current contract, keyboard nudge, freeze bypass |
| Revolution | revolutionSeconds | existing capability ranges and step; drag, arrows, double-click reset |
| Speaker angle | stereoSpreadDegrees | native-supported spread |
| Head yaw | headYawDegrees | bipolar; zero neutral |
| Output gain | outputTrim | display 20log10(linear), convert to same linear JSON key |
| Room size | spacePreset (0/1/2/3) | mutually exclusive accepted selection; existing room distance constraints |
| Distance | sourceDistanceMeters | real room maximum |
| Elevation | directElevationDegrees | native capability-gated; dynamic limits, not HTML placeholders |
| Ear align | hrtfElevationTrimDegrees | capability-gated; spectral alignment, not physical height |
| Reflections | roomAmount | percent view of 0..1 |
| Reverb | ambience | percent view of 0..1 |
| Power / Close | existing FX routing / owned editor lifecycle | actual accepted state, disabled rack/unavailable states, no fallback |
| Small/Large | editor size | 80% / 100%; no DSP mutation |
| Legacy upgrade | existing explicit action | only if capable; never auto-upgrade saved sessions |

Figma sample represents ORBIT STAGE with 127° spread, 2.7 m, 1.8 linear trim (+5.1 dB), reflections 100% and reverb 77%; no simulated live DSP state. Dynamic elevation sample [-20.5°,59.9°] derived from canonical room geometry; all ranges resolved at runtime. Preserve existing ACK queue, presets, identity/lease validation, adaptive timer and capability gates.

## Runtime implementation/acceptance still pending

1. Owner visual approval of actual Figma screenshots, compare with approved V12 artifact.
2. Build dedicated native V2 presentation skin around the same authoritative control model; independent cached raster blitting, dynamic tracks, focus, text, LED, speaker motion. Match face bounds, shadow padding, high-DPI and hit targets; no whole screenshot render. Avoid per-frame image decoding, GPU readback, allocating in audio callback or changing DSP.
3. Validate all five button states, long captions, popup preset, legacy upgrade and capability hide/reflow, keyboard accessibility, rejected ACK, room transitions, bypass, offline/retained lease handling. Render actual native windows at 80/100%, Windows DPI 100/150/200 and compare; check minimum labels and no clipping.
4. Run source contracts, Windows exact-head build, actual window proof and benchmark CPU/RAM/FPS/100-cycle lifecycle before FIELD. No production parity, performance, build or audio claim today.

## Global benchmark sources
- https://newsroom.sennheiser.com/dear-reality-releases-dearvr-pro-2-spatializer-plugin-p7zg0c — separation of spatial positioning and acoustic controls.
- https://soundparticles.com/products/energypanner/ — spatial movement visualization.
- https://www.liquidsonics.com/software/cinematic-rooms/ — professional acoustic-control workflow.
- https://help.uaudio.com/hc/en-us/articles/33194625601044-Lexicon-480L-Digital-Reverb-and-Effects-Manual — tactile hardware-style interface adapted to software.
These are principles, not copied proprietary artwork.

## Asset hashes

- room.png — 1536×864, Git blob aca819fed2480c09b66c3280255c89b050b0de68
- graphite.png — 1400×386, Git blob 527147d38e9a77ce409febf1184de1efbf7d2c04
- rotary.png — 480×480, Git blob 2fd395993283caa8f58908f220a32d46d4575776
- slider.png — 180×414, Git blob 4ccc4211e22c57732a3892dc3edc2923c623ada1
- preview-large.png — 900×537, Git blob 75313f49e19db8c252b33404c3eda4da2551b24c
- preview-small.png — 720×430, Git blob 31594ca7a2d36ffe55792af76d6f60304300e063
