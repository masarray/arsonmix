# SonKu V6 raised OFF — photographic front elevation

Owner requested stronger lower shadow for unpressed buttons without changing the flat front-facing V5 design. Original V5 RGBA source pixels retained; alpha-derived Gaussian contact shadow (sigma 2.2, offset y 5, strength .83) and soft directional shadow (sigma 5.2, offset y 11, strength .67) baked under idle/hover only. No new AI generation or SVG. Pixels with source alpha >=128 preserved exactly before PNG export; zero changed face-channel samples verified for all ten. Pressed/selected/disabled receive no new shadow. Common transparent canvas extended from 132 to 156 px, with identical original face placement and alpha-zero bottom row. Export PNG headers verified RGBA, 752x156 transport and 354x156 compact. Actual Figma proof: https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=19-2

Rendering note: map button face bounds independently of transparent shadow padding to prevent shrink or movement between states; do not clip bottom shadow. Native GUI integration and actual size/DPI qualification pending. Existing DSP and V5 unchanged.

References: https://m1.material.io/material-design/environment.html ; https://m1.material.io/material-design/elevation-shadows.html ; https://docs.blender.org/manual/nb/2.93/render/cycles/world_settings.html

- transport_idle.png — c7ec2e6e583e55215cb262d65d3b294609435a70
- transport_hover.png — c1debeca95381cea73433788128ba091409c92f9
- transport_pressed.png — 85dee9fcc6e03c486e44943435b19617a393cf30
- transport_selected.png — 855988c186e87bb6b3ba366762781044aead498d
- transport_disabled.png — 163b7e394f8682073fb97b72338320a940e74447
- compact_idle.png — 37fe2469ea60d1a1ee3432c774363b57b598a9f5
- compact_hover.png — 0739384d289cbd11a7b8882c1248c3bc7cc19a9c
- compact_pressed.png — 1e5d22fb690230cd3f3066da9f929ddce33fe871
- compact_selected.png — 4a55449b6f0776e3e9daef8413df1142c187f72c
- compact_disabled.png — 7855768d3507d4c4ef3c9d9a795ff35bbd71084c
