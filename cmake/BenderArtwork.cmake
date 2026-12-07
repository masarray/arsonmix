# SPDX-License-Identifier: AGPL-3.0-only
# FLUX V3.6 P0 isolated Figma static plate and control exports; no assembled GUI image.
function(armix_enable_native_bender target)
  if(NOT TARGET ARMixBenderArtwork)
    set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/bender-v34")
    set(root36 "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/bender-v36")
    juce_add_binary_data(ARMixBenderArtwork NAMESPACE BenderArtwork HEADER_NAME BenderArtwork.h SOURCES
      "${root36}/compact_plate_v36.png"
      "${root36}/expanded_plate_v36.png"
      "${root36}/close_idle.png"
      "${root36}/close_hover.png"
      "${root36}/close_pressed.png"
      "${root36}/header_idle.png"
      "${root36}/header_on.png"
      "${root36}/header_hover.png"
      "${root36}/header_pressed.png"
      "${root36}/preset_face.png"
      "${root36}/prev.png"
      "${root36}/next.png"
      "${root36}/settings.png"
      "${root36}/arrow_down.png"
      "${root36}/flatten_selector.png"
      "${root36}/pitch_glass.png"
      "${root36}/formant_glass.png"
      "${root36}/note_glass.png"
      "${root36}/mix_glass.png"
      "${root36}/motion_glass.png"
      "${root36}/wave_face.png"
      "${root36}/sync_face.png"
      "${root36}/dest_face.png"
      "${root36}/expand_face.png"
      "${root36}/route_face.png"
      "${root36}/neutral_cobalt_cap.png"
      "${root36}/vocal_grid.png"
      "${root36}/motion_grid.png"
      "${root36}/menu_shell.png"
      "${root36}/menu_hover.png"
      "${root36}/menu_selected.png"
      "${root}/pitch_shadow.png"
      "${root}/formant_shadow.png"
      "${root}/fine_shadow.png"
      "${root}/mix_shadow.png"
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
