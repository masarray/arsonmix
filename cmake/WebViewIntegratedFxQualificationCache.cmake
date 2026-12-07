# SPDX-License-Identifier: AGPL-3.0-only
# Integrated WebView qualification; no publication authorization.
# Keep the historical Beta.2 cache and public release guards immutable.
include("${CMAKE_CURRENT_LIST_DIR}/WebViewFullFxQualificationCache.cmake")
foreach(feature IN ITEMS
  ARMIX_NATIVE_OPTIC_CANDIDATE
  ARMIX_NATIVE_BENDER_CANDIDATE
  ARMIX_NATIVE_MULTIBAND_CANDIDATE
  ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
  set(${feature} ON CACHE BOOL "Integrated WebView native FX qualification")
endforeach()
