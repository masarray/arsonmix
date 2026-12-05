# SPDX-License-Identifier: AGPL-3.0-only
# Private and official M9 share the exact registry. An arbitrary tagged build
# cannot opt in: public distribution belongs only to the verified publisher.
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

function(armix_check_m9_public_context)
  if(NOT ARMIX_RELEASE_TAG STREQUAL "v0.5.0-beta.1" OR
     NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true" OR
     NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "workflow_dispatch" OR
     NOT "$ENV{GITHUB_REPOSITORY}" STREQUAL "masarray/arsonmix" OR
     NOT "$ENV{GITHUB_REF}" STREQUAL "refs/heads/releases/alpha/v0.5.0-beta.1" OR
     NOT "$ENV{GITHUB_WORKFLOW_REF}" STREQUAL "masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@refs/heads/releases/alpha/v0.5.0-beta.1" OR
     NOT "$ENV{GITHUB_SHA}" STREQUAL "${ARMIX_BUILD_SOURCE_SHA}" OR
     NOT "$ENV{GITHUB_SHA}" MATCHES "^[0-9a-f]+$")
    message(FATAL_ERROR "Tagged M9 profile requires the exact official Windows publisher context")
  endif()
  string(LENGTH "$ENV{GITHUB_SHA}" source_len)
  if(NOT source_len EQUAL 40)
    message(FATAL_ERROR "Tagged M9 profile requires an immutable source SHA")
  endif()
endfunction()

function(armix_check_m9_beta_qualification)
  if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
     NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64")
    message(FATAL_ERROR "M9 qualification requires Windows x64")
  endif()
  if(NOT "$ENV{FIELD_PREVIEW}" STREQUAL "")
    message(FATAL_ERROR "M9 qualification cannot use ARMIX_RELEASE_TAG or FIELD_PREVIEW outside the official publisher")
  endif()
  if(ARMIX_RELEASE_TAG)
    armix_check_m9_public_context()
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
