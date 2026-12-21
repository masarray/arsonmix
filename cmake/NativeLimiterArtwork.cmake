# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_limiter_editor REPO)
  set(ART "${CMAKE_CURRENT_BINARY_DIR}/limiter-native-art")
  set(SOURCE "${REPO}/assets/fx/titanium-compressor")
  file(MAKE_DIRECTORY "${ART}")
  configure_file("${SOURCE}/compressor_knob.png" "${ART}/limiter_cap.png" COPYONLY)
  configure_file("${SOURCE}/compressor_brushed.jpg" "${ART}/limiter_metal.jpg" COPYONLY)
  # Same licensed Doto Black face used by the approved native FX family.
  configure_file("${REPO}/assets/fx/sonku-native/flagship-v2/Doto.ttf" "${ART}/limiter_doto.ttf" COPYONLY)
  juce_add_binary_data(NativeLimiterAssets HEADER_NAME NativeLimiterArtwork.h NAMESPACE NativeLimiterArtworkBinary
    SOURCES "${ART}/limiter_cap.png" "${ART}/limiter_metal.jpg" "${ART}/limiter_doto.ttf")
endfunction()
