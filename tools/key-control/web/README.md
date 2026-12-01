# KeyControl — owner-approved V6 visual master

Status: **UI baseline only, not an installed or live DSP effect.**
Owner approved the local V6 Clean Hardware Edition on 2026-12-01. Preserve the supplied HTML without modification.

- Source: `ArSonMix_KeyControl_V6.html` (82,054 bytes).
- SHA-256: `da84e8bd75496c76f8f91926ae0e7243e0989491b4fea61170008638924a297d`
- Git blob: `dd985f5d27f73ccb531e6f8d04c9566d7f51353a`
- Base qualification commit: `3d23b8a4d29e56aff8ba81a6234cd492b78bb7d8`.
- Run: `python tools/key-control/web/v6_smoke.py tools/key-control/web/ArSonMix_KeyControl_V6.html` (Python Playwright + installed Chromium; optional executable path as second argument).
- Local Chromium: PASS at six widths (320, 390, 500, 660, 820, 1000), 0 page errors; visual/interaction only.

## Locked UX
Do not redraw the hardware face, picker, grip, glyphs, colors, typography, spacing, chrome, fixed readout, or simplify the rotary animation. Preserve the exact source as immutable reference. No extra labels, presets, quality controls, timbre switches, or detent sound controls. The panel is 780 CSS px at its desktop design width. Flat/sharp vertically centered with the wheel; fixed readout and reset; mechanical detent, elastic grip, drag, wheel and keyboard behavior. Range -6..+6 integer semitones; reset 0. Shared semantic power/close classes and dimensions. Closing must preserve instance state.

## Production integration gates (not yet implemented)
1. Qualify a pinned mature polyphonic DSP backend (Signalsmith Stretch candidate; review license/dependencies, RT allocation, measured latency, peak callback cost, stereo full-mix listening and tempo preservation). Automatic quality/timbre policy; no exposed quality toggle. No fake DSP or pass-through advertised as KeyControl.
2. Reuse native builtin registration, prepared graph, lifecycle and mailbox; declare measured fixed latency, maintain bypass alignment and respect existing route/PDC gates. No global audio restart for key or bypass changes. Do not delay independent live microphone monitors merely to align unrelated music.
3. Reuse the V6 rendering and animation implementation in the existing native WebView resource pipeline (Anti Noiz native_entry/native_transport as precedent). Only scope CSS and replace local demo state/control hooks with identity-fenced accepted native snapshot/ACK bridge. Command target and animation position are UI state, not accepted DSP state. Coalesce requests with stale ACK rejection; no PCM in WebView; close detaches resources without resetting DSP. Use actual host graph power semantics (ON, insert off, rack/global off, unavailable). No additional UI controls.
4. Compare screenshots at identical viewport, DPI, font and state (-6,0,+2,+6, bypass and intermediate detent/grip frames); check geometry, input parity, host ACK rejection/timeout, reopen and workspace recall. Run full native/Windows integration and physical listening/latency/stress qualification before declaring ready.
5. No changes to qualification, main, release, or existing mixer behavior until separately approved.

The standalone HTML and smoke test are deliberately not registered in the operator FX picker. Byte parity is verified; native visual/runtime parity remains pending.
