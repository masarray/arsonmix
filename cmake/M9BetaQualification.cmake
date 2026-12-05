# SPDX-License-Identifier: AGPL-3.0-only
# Private qualification profile. This module must not authorize tagged builds.
set(ARMIX_M9_BETA_REQUIRED_ON
  ARMIX_NATIVE_ANTIVALS_CANDIDATE
  ARMIX_NATIVE_HARMONY_V2_CANDIDATE
  ARMIX_SONKU_NATIVE_GUI_PILOT
  ARMIX_SONKU_APPROVED_P99_MAIN
  ARMIX_IMMERSIB_RELEASE_CANDIDATE
  ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH
  ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH)
set(ARMIX_M9_BETA_REQUIRED_OFF
  ARMIX_NATIVE_LIMITER_CANDIDATE
  ARMIX_NATIVE_ENHANCER_CANDIDATE
  ARMIX_NATIVE_KEYCONTROL_CANDIDATE)

function(armix_check_m9_beta_qualification)
  if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
     NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64")
    message(FATAL_ERROR "M9 qualification requires Windows x64")
  endif()
  if(NOT "${ARMIX_RELEASE_TAG}" STREQUAL "" OR
     NOT "$ENV{FIELD_PREVIEW}" STREQUAL "")
    message(FATAL_ERROR "M9 qualification cannot use ARMIX_RELEASE_TAG or FIELD_PREVIEW")
  endif()
  foreach(flag IN LISTS ARMIX_M9_BETA_REQUIRED_ON)
    if(NOT DEFINED ${flag} OR NOT ${flag})
      message(FATAL_ERROR "M9 qualification requires ${flag}=ON")
    endif()
  endforeach()
  foreach(flag IN LISTS ARMIX_M9_BETA_REQUIRED_OFF)
    if(NOT DEFINED ${flag} OR ${flag})
      message(FATAL_ERROR "M9 qualification requires ${flag}=OFF")
    endif()
  endforeach()
  get_cmake_property(flags CACHE_VARIABLES)
  foreach(flag IN LISTS flags)
    if(flag MATCHES "^ARMIX_(NATIVE_.*_CANDIDATE|SONKU_EXPERIMENTAL_.*)$" AND
       ${flag} AND NOT flag IN_LIST ARMIX_M9_BETA_REQUIRED_ON)
      message(FATAL_ERROR "Unadmitted M9 candidate flag: ${flag}")
    endif()
  endforeach()
endfunction()
