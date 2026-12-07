# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_optic_v22_assets target)
  set(root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/..")
  set(d "${root}/assets/fx/optic-v22")
  if(NOT TARGET ARMixOpticV22Assets)
    juce_add_binary_data(ARMixOpticV22Assets NAMESPACE OpticV22Assets
      HEADER_NAME OpticV22Binary.h SOURCES
      "${d}/lens.png"
      "${d}/well.png"
      "${d}/trim_rim.png"
      "${d}/trim_face.png"
      "${d}/power_led.png"
      "${d}/signal_led.png"
      "${d}/led_character.png"
      "${d}/led_effect.png"
      "${d}/led_space.png"
      "${d}/signal_ambient.png"
      "${d}/signal_bloom.png"
      "${d}/signal_core.png"
      "${d}/shell.png"
      "${d}/chassis.png"
      "${d}/source/precision_chassis_v24.svg"
      "${d}/preset_glass.png"
      "${d}/power_key.png"
      "${d}/selector.png"
      "${d}/display_glass.png"
      "${d}/reflection.png"
      "${d}/lower_deck.png"
      "${d}/key_housing.png"
      "${d}/key_top.png"
      "${d}/quick_key.png"
      "${d}/utility_key.png"
      "${d}/display_bevel.png"
      "${d}/popup_bezel.png"
      "${d}/popup_glass.png"
      "${d}/popup_lamp_off.png"
      "${d}/popup_lamp_character.png"
      "${d}/popup_lamp_effect.png"
      "${d}/popup_lamp_space.png")
  endif()
  if(NOT TARGET ARMixReverbInterFont)
    juce_add_binary_data(ARMixReverbInterFont NAMESPACE ARMixReverbInter
      HEADER_NAME ARMixReverbInterBinary.h SOURCES "${root}/assets/fx/reverb/Inter-Regular.ttf")
  endif()
  if(NOT TARGET ARMixRappSonDoto)
    juce_add_binary_data(ARMixRappSonDoto NAMESPACE RappSonFonts
      HEADER_NAME RappSonFonts.h SOURCES "${root}/assets/fx/sonku-native/flagship-v2/Doto.ttf")
  endif()
  target_link_libraries(${target} PRIVATE ARMixOpticV22Assets ARMixReverbInterFont ARMixRappSonDoto)
endfunction()
