# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_legacy_harmony_editor REPO)
  set(ART "${REPO}/assets/fx/harmonice-keydeck")
  juce_add_binary_data(NativeLegacyHarmonyAssets
    HEADER_NAME NativeLegacyHarmonyArtwork.h NAMESPACE NativeLegacyHarmonyArtworkBinary
    SOURCES "${ART}/keydeck_grain.png" "${ART}/keydeck_cap.png"
      "${ART}/keydeck_rail.svg" "${ART}/keydeck_spindle.svg" "${ART}/keydeck_lens.svg"
      "${ART}/keydeck_color50.svg" "${ART}/keydeck_space.svg" "${ART}/keydeck_wet.svg" "${ART}/keydeck_gain.svg"
      "${REPO}/assets/fx/reverb/Inter-Regular.ttf"
      "${REPO}/assets/fx/sonku-native/flagship-v2/Inter-SemiBold.otf")
endfunction()
