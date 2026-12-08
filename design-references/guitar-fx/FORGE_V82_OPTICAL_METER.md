# FORGE V8.2 — Landscape optical meter admission (first native slice)

Owner correction: LED aperture is landscape W:H=2:1, not portrait.
Figma master: https://www.figma.com/design/7vGCrwSPwYDRFofqrkAO5Z?node-id=1-2
Assembly and inspection: https://www.figma.com/design/7vGCrwSPwYDRFofqrkAO5Z?node-id=1-98
Exact Figma RGBA 4x export: gfx-v82-optical-meter.png, 1264 x 116, 25272 bytes, blob 1a9fa817d9de3b63c7667d5f88f1314237bf1722.
Logical 316 x 29; 30 cells; first x=8, y=12.5, pitch=10, aperture 8 x 4. Same V51 fixed eight-stop gradient and nearest 2 dB step, 850ms peak hold, 120ms/step decay. Peak cell uses same ramp. Frame PNG stays static.
Current native editor: two optical lanes in persistent footer; actual dBFS readback in header. UI-only message timer samples existing processor peak/serial, bounded stale readback. Shared immutable decoded PNG; no new audio work, no graph or DSP change.
V8.2 header signature is staged but not installed into V7 (avoid mislabel). Original seven-state Figma file key is rejected by connector validation; complete visual migration cannot be verified without access to exact masters. Do not substitute generated artwork or claim V8.2 parity. Existing V7 controls/geometry remain in place.
Next: exact original artwork admission and contextual native renderer; then Smart Gear Audition & Expandable Rig Architecture, preserving processor-owned bank state and fixed latency. No unsupported gear exposed as working; no DSP expansion before visual admission.
