# Precision Raster native qualification

The 1040 × 612 approved local raster candidate can be embedded into the exact existing JUCE editor for local qualification without Figma or a runtime file dependency. The default build still embeds V5 until the new binary is committed and reviewed. The explicit CMake cache entry validates the exact optimized PNG (SHA-256 6d530b49100b51f1fed24a06212a57a4af414d1fdad987233404cff3eba3bb4b). No DSP or session format changes.

1. Extract Harmony-PNG-optimized.zip.
2. Run `python tools/harmony-v2/verify_raster_fit.py <extracted-directory>` (Pillow). Decoded RGB/indexed PNG storage is accepted; mirror, 28 control rectangles and clear waveform/voice regions are checked.
3. Configure the normal Windows build in a **separate build directory** with `-DARMIX_HARMONY_PRECISION_CHASSIS:FILEPATH=<absolute-path-to-chassis.png>` alongside the existing platform and dependency options.
4. Build ARMixHarmonyV2NativeTests and run HarmonyV2NativeAdapterAndEditor with HARMONY_V2_VISUAL_ARTIFACT_DIR set to a writable directory; inspect actual idle, voiced, next frame, silence and extreme-control rasters. Then build the FIELD candidate with the same configure option.
5. Do not admit a visual candidate to default until actual native rasters are reviewed; do not release a local override build.

The connector currently cannot transfer local raw PNG bytes to the repo. The option is an explicit build-time qualification path, not an automatic fallback or permanent runtime skin system. The approved V4 knobs are already in BinaryData. No merge or release.
