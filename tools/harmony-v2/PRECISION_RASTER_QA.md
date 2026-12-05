# Harmony V2 precision raster candidate — offline QA

User approved continuing the raster concept with precision refinements. Native V5 remains untouched until artwork transfer and runtime verification.

Local candidate: 1040 x 612; side wings exact mirrored pixels; horizontal shells remapped without aggressive vertical stretching; sampled brushed-metal mounts under top and bottom controls. Static chassis reproduced byte-for-byte. Local Pillow verification: 22/22 tested rectangles have complete support (alpha >128, including mounts); mirror exact; opaque composite.

SHA-256 chassis: a10585ff86d75ba8fcb1e252fbe64a1ee5ac9f155aa61c488d5c25dbc276028f

The standalone ZIP provided in chat contains left/right/top/bottom PNGs, mount layers, chassis, illustrative composition, build script and verification report. PNG transfer to Figma is blocked by upload-host DNS failure in local environment. The ZIP is not yet committed. Preview uses V3 captured control examples, not V4 caps and not runtime audio evidence.

After obtaining the ZIP, extract into a directory and run:
`python tools/harmony-v2/verify_raster_fit.py <extracted-directory>` (Pillow required).

This check measures mount coverage and symmetry, not contrast, clearance, actual hit testing, or runtime visual parity. It is an offline candidate gate, not a CI pass. No runtime, DSP, CMake or Figma artwork change, merge or release in this milestone.
