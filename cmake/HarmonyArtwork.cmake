# V12 artwork and control geometry are a coupled compile-time contract.
set(ARMIX_HARMONY_PRECISION_CHASSIS "" CACHE FILEPATH "Retired V6 artwork override")
if(ARMIX_HARMONY_PRECISION_CHASSIS)
  message(FATAL_ERROR "V6 artwork override is incompatible with V12 layered geometry; clear ARMIX_HARMONY_PRECISION_CHASSIS")
endif()
set(ARMIX_HARMONY_CHASSIS_RESOURCE "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/harmony-v2/hv12_console_background.png")
set(ARMIX_HARMONY_FOREGROUND_RESOURCE "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/harmony-v2/hv12_opaque_side_foreground.png")
