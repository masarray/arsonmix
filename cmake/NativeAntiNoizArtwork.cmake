# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_anti_noiz_editor REPO)
  set(ART "${CMAKE_CURRENT_BINARY_DIR}/anti-noiz-native-art")
  set(SOURCE "${REPO}/site/preview-v2/assets")
  file(MAKE_DIRECTORY "${ART}")
  configure_file("${REPO}/assets/fx/titanium-compressor/compressor_knob.png" "${ART}/antinoiz_cap.png" COPYONLY)
  configure_file("${SOURCE}/geq31-brushed-metal.jpg" "${ART}/antinoiz_metal.jpg" COPYONLY)
  juce_add_binary_data(NativeAntiNoizAssets HEADER_NAME NativeAntiNoizArtwork.h NAMESPACE NativeAntiNoizArtworkBinary
    SOURCES "${ART}/antinoiz_cap.png" "${ART}/antinoiz_metal.jpg")
endfunction()
