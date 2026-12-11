# ArSonMix approved application icon — PRISM METAL

Owner approved 11 December 2026: AURORA PRISM METAL, full bleed. The circular stereo LED meter / silver fader artwork uses the entire 1024 × 1024 canvas, with transparent corners and no additional padding. Figma master: https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=856-13348 .

- `brand-master-1024.png` is the canonical owner-approved PNG export (Git blob `fae6ce23727521482575eba1607368968f3277da`). All resolutions derive directly from it using alpha-aware area resampling; no enlarged 128px source.
- `brand-source-128.png` is retained as a derived compatibility asset, not a second source. `brand-512.png` supplies the README and website hero.
- `brand-master-1254.png` remains unchanged as an archived previous identity; it is not used to generate the new icon.
- `python scripts/sync_brand_assets.py` regenerates the committed PNG/ICO package; `--check` independently verifies exact RGBA pixels for all PNG and ICO frames and unchanged web manifest/hero alias. PNG compression differences are immaterial.
- CMake/JUCE embeds the same generated 256px and 32px resources; the existing Inno Setup icon and site favicon paths use the committed package. The independent compiled PE icon gate remains required for Windows binary delivery.

Branding-only change; original AURORA V4 splash, approved mixer GUI, DSP and audio routing remain untouched.
