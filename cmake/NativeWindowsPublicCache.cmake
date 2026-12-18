# SPDX-License-Identifier: AGPL-3.0-only
# Used by the protected Native Windows qualifier, never by private FIELD.
include("${CMAKE_CURRENT_LIST_DIR}/NativeWindowsPublicProfile.cmake")
foreach(feature IN LISTS ARMIX_NATIVE_WINDOWS_PUBLIC_REQUIRED)
  set(${feature} ON CACHE BOOL "Required by the Native Windows product profile")
endforeach()
foreach(feature IN LISTS ARMIX_NATIVE_WINDOWS_PUBLIC_EXCLUDED)
  set(${feature} OFF CACHE BOOL "Excluded from the Native Windows product profile")
endforeach()
