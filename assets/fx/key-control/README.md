# KeyControl V6.1 desktop material layer

`key_v61_face.png` is a 680 × 266 material export from the repository's
approved [KeyControl V6.1 HTML](../../../tools/key-control/web/ArSonMix_KeyControl_V6.html).
Source SHA-256:
`1355ac38a4f50fe1767c05e7acecb7f7ab77af6dee44be195a7ed42a9a9aea0d`.
No externally sourced artwork. The text and hardware surfaces in the original
are part of the material; pitch numbers, position, power, Close and bypass
state are drawn independently in the native editor, not captured live.

For regeneration in Chromium, load that source at 740 × 320 CSS pixels,
DPR 1, reduced motion. Once the Canvas texture is ready, hide only
`#readout`, `#bypass` and `#close` with `visibility:hidden` so their
layout does not shift. Copy the Canvas texture `tex` into `#drum` with
`clearRect` followed by `drawImage(tex,0,0)`, then capture only `#panel`.
The approved standalone source is development/build reference only, never
a runtime requirement of this editor.
