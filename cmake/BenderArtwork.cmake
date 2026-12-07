# SPDX-License-Identifier: AGPL-3.0-only
# Approved FLUX V3.4 layer exports. No full-panel screenshot or public asset fetch.
function(armix_enable_native_bender target)
  if(NOT TARGET ARMixBenderArtwork)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/bender-v34")
    juce_add_binary_data(ARMixBenderArtwork NAMESPACE BenderArtwork HEADER_NAME BenderArtwork.h SOURCES
      "${root}/compact_body.png"
      "${root}/expanded_rail.png"
      "${root}/motion_body.png"
      "${root}/compact_controls.png"
      "${root}/motion_controls.png"
      "${root}/pitch_cap.png"
      "${root}/formant_cap.png"
      "${root}/fine_cap.png"
      "${root}/mix_cap.png"
      "${root}/pitch_shadow.png"
      "${root}/formant_shadow.png"
      "${root}/fine_shadow.png"
      "${root}/mix_shadow.png"
      "${root}/active_off.svg"
      "${root}/active_on.svg"
      "${root}/link_off.svg"
      "${root}/link_on.svg"
      "${root}/flatten_off.svg"
      "${root}/flatten_on.svg"
      "${root}/tab_off.svg"
      "${root}/tab_on.svg"
      "${root}/mode_off.svg"
      "${root}/mode_on.svg"
      "${root}/indicator_off.svg"
      "${root}/indicator_on.svg")
  endif()
  target_link_libraries(${target} PRIVATE ARMixBenderArtwork)
  target_compile_definitions(${target} PRIVATE ARMIX_NATIVE_BENDER_CANDIDATE=1)
endfunction()
