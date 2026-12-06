# Original Figma hardware layers; no runtime asset lookup or full-face screenshot.
function(armix_enable_multiband_v41_assets target)
  if(NOT TARGET ARMixMultibandV41Assets)
    juce_add_binary_data(ARMixMultibandV41Assets
      NAMESPACE MultibandV41Assets HEADER_NAME MultibandV41Binary.h
      SOURCES
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/multiband-v41/chassis.png"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/multiband-v41/fader.png"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../assets/fx/multiband-v41/thumb.png")
  endif()
  target_link_libraries(${target} PRIVATE ARMixMultibandV41Assets)
endfunction()
