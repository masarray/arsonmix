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
      "${root}/mix_shadow.png")
  endif()
  target_link_libraries(${target} PRIVATE ARMixBenderArtwork)
  target_compile_definitions(${target} PRIVATE ARMIX_NATIVE_BENDER_CANDIDATE=1)
endfunction()
