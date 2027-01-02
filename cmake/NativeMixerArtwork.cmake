# Shared exact-artwork staging for probe and product.
include("${CMAKE_CURRENT_LIST_DIR}/EmbeddedInter.cmake")

function(armix_stage_native_mixer_artwork REPO ART)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  execute_process(COMMAND "${Python3_EXECUTABLE}" "${REPO}/scripts/stage_native_mixer_artwork.py" --out "${ART}" RESULT_VARIABLE result)
  if(NOT result EQUAL 0)
    message(FATAL_ERROR "Original artwork staging failed")
  endif()
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${REPO}/scripts/stage_native_mixer_artwork.py"
    "${REPO}/scripts/compose_operator_ux.py"
    "${REPO}/design-references/native-svg-mixer/assets.json"
    "${REPO}/site/preview-v2/assets/mixer-hardware-artwork.css"
    "${REPO}/site/preview-v2/assets/mixer-gain-knob-brushed-steel.png"
    "${REPO}/site/preview-buttons/assets/mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png"
    "${REPO}/site/preview-buttons/assets/mixer-keys-thin-flat-v9-pfl-font-matched-57x30.png"
    "${REPO}/site/preview-v2/index.html")
  set(GLASS_06 "${REPO}/design-references/native-svg-mixer/black-glass-06")
  juce_add_binary_data(NativeMixerArtwork NAMESPACE NativeMixerArtworkBinary HEADER_NAME NativeMixerArtworkBinary.h SOURCES
    "${ART}/keys.png" "${ART}/pfl.png" "${ART}/silver.png" "${ART}/rose.png"
    "${REPO}/assets/icon/arsonmix-128.png"
    "${REPO}/design-references/native-svg-mixer/instrument_icons.png"
    "${REPO}/design-references/native-svg-mixer/smart_io_audio_interface.png"
    "${REPO}/design-references/native-svg-mixer/smart_io_robo_pet.png"
    "${REPO}/design-references/native-svg-mixer/smart_io_robo_pet_front.png"
    "${REPO}/design-references/native-svg-mixer/smart_io_thought_bubble.png"
    "${REPO}/design-references/native-svg-mixer/smart_io_chat_bubble.png"
    "${REPO}/site/preview-v2/assets/geq31-brushed-metal.jpg"
    "${REPO}/site/preview-v2/assets/auto-ducker-brushed-v6.png"
    "${REPO}/site/preview-v2/assets/format-hardware-25x15-2x1.png"
    "${ART}/pan.png" "${ART}/gain.png" "${ART}/grain.png" "${ART}/route.svg" "${ART}/fx.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_power_on.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_power_off.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_remove.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_face_on.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_face_off.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_face_remove.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_face_remove_press.svg"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_header.png"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_well.png"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_row_on.png"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_row_off.png"
    "${REPO}/design-references/native-svg-mixer/fx-rack/rack_add.png"
    "${REPO}/design-references/native-svg-mixer/webview-parity/phase.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/rail_route.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/rail_fx.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/rail_wire.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/wire_out.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/wire_in.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/wire_in_dot.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/wire_level_webview.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/ribbon_sof.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/ribbon_plugins.svg"
    "${REPO}/design-references/native-svg-mixer/webview-parity/ribbon_power.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_cover.png"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_prev.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_stop.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_play.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_next.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_optical_loop.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_prism_bezel.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_prism_brand.svg"
    "${REPO}/design-references/native-svg-mixer/player-optical/player_prism_brand_glyph.svg"
    "${GLASS_06}/bank_prev.svg" "${GLASS_06}/bank_next.svg" "${GLASS_06}/disclosure.svg"
    "${GLASS_06}/mixer_idle.svg" "${GLASS_06}/mixer_active.svg"
    "${GLASS_06}/player_idle.svg" "${GLASS_06}/player_active.svg"
    "${GLASS_06}/fx_idle.svg" "${GLASS_06}/fx_active.svg"
    "${GLASS_06}/routing_idle.svg" "${GLASS_06}/routing_active.svg"
    "${GLASS_06}/scenes_idle.svg" "${GLASS_06}/scenes_active.svg"
    "${GLASS_06}/audio_io_idle.svg" "${GLASS_06}/audio_io_active.svg")
  # MixerHardwareArtwork.h renders labels with the bundled Inter. Carry its
  # generated header and binary data to every artwork consumer, including isolated FX probes.
  armix_embed_inter("${REPO}")
  target_link_libraries(NativeMixerArtwork INTERFACE ARMixReverbInterFont)
endfunction()
