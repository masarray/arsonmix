# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_enhancer_editor REPO)
  set(SEED "${REPO}/design-references/enhancer")
  set(PREFIX "${REPO}/site/preview-v2/assets")
  set(OUT "${CMAKE_CURRENT_BINARY_DIR}/enhancer-native-art")
  file(MAKE_DIRECTORY "${OUT}")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${SEED}/index.html")
  file(READ "${SEED}/index.html" APPROVED)
  # Extract only the original approved logo, not the full face or any control.
  string(FIND "${APPROVED}" "<svg class=\"signature-wordmark\"" START)
  if(START EQUAL -1)
    message(FATAL_ERROR "Approved Enhancer logo is absent")
  endif()
  string(SUBSTRING "${APPROVED}" ${START} -1 MARK)
  string(FIND "${MARK}" "</svg>" STOP)
  if(STOP EQUAL -1)
    message(FATAL_ERROR "Approved Enhancer logo is incomplete")
  endif()
  math(EXPR LENGTH "${STOP}+6")
  string(SUBSTRING "${MARK}" 0 ${LENGTH} MARK)
  string(REPLACE "<svg " "<svg xmlns=\"http://www.w3.org/2000/svg\" " MARK "${MARK}")
  file(CONFIGURE OUTPUT "${OUT}/enhancer_wordmark.svg" CONTENT "${MARK}" @ONLY)
  configure_file("${PREFIX}/mixer-gain-knob-brushed-steel.png" "${OUT}/enhancer_knob.png" COPYONLY)
  juce_add_binary_data(NativeEnhancerAssets HEADER_NAME NativeEnhancerArtwork.h NAMESPACE NativeEnhancerArtworkBinary SOURCES
      "${OUT}/enhancer_wordmark.svg" "${OUT}/enhancer_knob.png"
      "${SEED}/assets/kt88-cold.png" "${SEED}/assets/kt88-warm.png" "${PREFIX}/geq31-brushed-metal.jpg"
      "${REPO}/assets/fx/sonku-native/flagship-v2/Doto.ttf")
endfunction()
