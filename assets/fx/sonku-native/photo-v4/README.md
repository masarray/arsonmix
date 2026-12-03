# SonKu photographic PNG skin V4 — visual candidate (not runtime)

Owner rejected prior vector-looking V2/V3 buttons. This set is a direct raster-generated image, not an SVG export. Five individually cropped transparent RGBA PNG assets, 1024x190 each, no text/LED baked. Source Figma https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=12-2 ; individual image layer proof https://www.figma.com/design/V7DloP9sRyEDM2rinWwdOz?node-id=13-2 . Photographic source decoded as RGBA 1536x1024 with 708537 alpha-zero pixels and transparent corners. Each sprite crop is a separate image-only node.

Asset candidates are deliberately not wired into the existing approved GUI yet: native transport button is 151x35, room/size keys require matched compact proportions and image padding/alpha/placement review. Do not use previous vector-derived V3 as substitute; retain V12 approved canonical and current native functional code until artwork quality is confirmed. No DSP change, build, merge or release. 

- `transport_idle.png` — git blob 00726823c6491471f04e6ddf27a83f0f5dc06726
- `transport_hover.png` — git blob 8c3f46bbace22449956d44f71f7658fb143e0aa7
- `transport_pressed.png` — git blob 437db10a42aeee8577bf3ab54f7b44ecd4cab430
- `transport_selected.png` — git blob bb5b83920ba323646a3885f05d19885bc2f7d742
- `transport_disabled.png` — git blob cbf4aa537640275f16014708bd3ce2244e5ee4dd
