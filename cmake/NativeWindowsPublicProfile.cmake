# SPDX-License-Identifier: AGPL-3.0-only
# This checks build identity, not permission to publish. The protected publisher
# must separately verify signed assets, inventory, migration and hardware FAT.
set(ARMIX_NATIVE_WINDOWS_PUBLIC_TAG "v0.5.0-beta.7")
set(ARMIX_NATIVE_WINDOWS_PUBLIC_REQUIRED
  ARMIX_NATIVE_MIXER_PILOT ARMIX_NATIVE_MIXER_PRIMARY ARMIX_NATIVE_WEBVIEW_FREE
  ARMIX_BROWSER_WORKSPACE ARMIX_NATIVE_BENDER_CANDIDATE ARMIX_NATIVE_MULTIBAND_CANDIDATE
  ARMIX_NATIVE_ANTIVALS_CANDIDATE ARMIX_NATIVE_RAPPSON_CANDIDATE
  ARMIX_NATIVE_HARMONY_V2_CANDIDATE ARMIX_NATIVE_ENHANCER_CANDIDATE
  ARMIX_NATIVE_LIMITER_CANDIDATE ARMIX_NATIVE_KEYCONTROL_CANDIDATE
  ARMIX_SONKU_NATIVE_GUI_PILOT ARMIX_SONKU_APPROVED_P99_MAIN
  ARMIX_IMMERSIB_RELEASE_CANDIDATE)
set(ARMIX_NATIVE_WINDOWS_PUBLIC_EXCLUDED
  ARMIX_NATIVE_OPTIC_CANDIDATE ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE
  ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD
  ARMIX_M9_BETA_QUALIFICATION ARMIX_M9_PRIVATE_RC ARMIX_ARSONLINK_LAN_DEV)

function(armix_check_native_windows_public_context source_sha)
  set(ref "refs/heads/releases/alpha/${ARMIX_NATIVE_WINDOWS_PUBLIC_TAG}")
  set(workflow "masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@${ref}")
  string(LENGTH "${source_sha}" sha_length)
  if(NOT ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG OR
     NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR
     NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64" OR
     NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true" OR
     NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "workflow_dispatch" OR
     NOT "$ENV{GITHUB_REPOSITORY}" STREQUAL "masarray/arsonmix" OR
     NOT "$ENV{GITHUB_REF}" STREQUAL "${ref}" OR
     NOT "$ENV{GITHUB_WORKFLOW_REF}" STREQUAL "${workflow}" OR
     NOT sha_length EQUAL 40 OR NOT source_sha MATCHES "^[0-9a-f]+$" OR
     NOT "$ENV{GITHUB_SHA}" STREQUAL "${source_sha}" OR
     NOT "$ENV{FIELD_PREVIEW}" STREQUAL "")
    message(FATAL_ERROR "Native Windows beta requires the exact protected Windows publisher context")
  endif()
  armix_check_native_windows_product_flags()
endfunction()

# Release-candidate builds are not an alternative path to authorize publication.
# They share the shipping FX manifest but cannot supply a public release tag.
function(armix_check_native_windows_rc_context source_sha)
  string(LENGTH "${source_sha}" sha_length)
  set(expected_version "0.5.0-beta.7")
  if("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta8")
    set(expected_version "0.5.0-beta.8")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta9")
    set(expected_version "0.5.0-beta.9")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta10")
    set(expected_version "0.5.0-beta.10")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta11")
    set(expected_version "0.5.0-beta.11")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta12")
    set(expected_version "0.5.0-beta.12")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta13")
    set(expected_version "0.5.0-beta.13")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta14")
    set(expected_version "0.5.0-beta.14")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta15")
    set(expected_version "0.5.0-beta.15")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta16")
    set(expected_version "0.5.0-beta.16")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta18")
    set(expected_version "0.5.0-beta.18")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta19")
    set(expected_version "0.5.0-beta.19")
  elseif("$ENV{GITHUB_HEAD_REF}" STREQUAL "qualification/native-windows-beta20")
    set(expected_version "0.5.0-beta.20")
  endif()
  if(ARMIX_RELEASE_TAG OR NOT WIN32 OR NOT MSVC OR
     NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64" OR
     NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true" OR
     NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "pull_request" OR
     NOT "$ENV{GITHUB_REPOSITORY}" STREQUAL "masarray/arsonmix" OR
     NOT "$ENV{GITHUB_HEAD_REF}" MATCHES "^qualification/native-windows-beta([789]|10|11|12|13|14|15|16|18|19|20)$" OR
     NOT "$ENV{ARMIX_NATIVE_RC_VERSION}" STREQUAL "${expected_version}" OR
     NOT "$ENV{GITHUB_BASE_REF}" STREQUAL "main" OR
     NOT "$ENV{GITHUB_WORKFLOW_REF}" MATCHES "^masarray/arsonmix/[.]github/workflows/native-mixer-hardware[.]yml@refs/pull/[0-9]+/merge$" OR
     NOT "$ENV{ARMIX_NATIVE_BETA7_RC}" STREQUAL "true" OR
     NOT sha_length EQUAL 40 OR NOT source_sha MATCHES "^[0-9a-f]+$" OR
     NOT "$ENV{EXPECTED_SOURCE_SHA}" STREQUAL "${source_sha}" OR
     NOT "$ENV{FIELD_PREVIEW}" STREQUAL "")
    message(FATAL_ERROR "Native Windows RC requires the exact read-only qualification PR")
  endif()
  armix_check_native_windows_product_flags()
endfunction()

function(armix_check_native_windows_product_flags)
  foreach(feature IN LISTS ARMIX_NATIVE_WINDOWS_PUBLIC_REQUIRED)
    if(NOT ${feature})
      message(FATAL_ERROR "Native Windows beta requires ${feature}")
    endif()
  endforeach()
  foreach(feature IN LISTS ARMIX_NATIVE_WINDOWS_PUBLIC_EXCLUDED)
    if(${feature})
      message(FATAL_ERROR "Native Windows beta excludes ${feature}")
    endif()
  endforeach()
  # P99 is already the approved base so its required earlier experiment switches
  # are not accepted from cache. The approved preset sets inherited internals.
  get_cmake_property(all_flags CACHE_VARIABLES)
  foreach(feature IN LISTS all_flags)
    if(feature MATCHES "^ARMIX_SONKU_EXPERIMENTAL_" AND ${feature})
      message(FATAL_ERROR "Native Windows beta excludes research option ${feature}")
    endif()
  endforeach()
endfunction()
