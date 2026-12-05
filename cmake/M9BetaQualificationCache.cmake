# SPDX-License-Identifier: AGPL-3.0-only
# Use -C on a clean build tree. No FORCE: a stale value fails validation.
include("${CMAKE_CURRENT_LIST_DIR}/M9BetaQualification.cmake")
set(ARMIX_M9_BETA_QUALIFICATION ON CACHE BOOL "Verify private M9 Beta-profile qualification")
foreach(flag IN LISTS ARMIX_M9_BETA_REQUIRED_ON)
  set(${flag} ON CACHE BOOL "Required by private M9 Beta qualification")
endforeach()
foreach(flag IN LISTS ARMIX_M9_BETA_REQUIRED_OFF)
  set(${flag} OFF CACHE BOOL "Excluded from private M9 Beta qualification")
endforeach()
