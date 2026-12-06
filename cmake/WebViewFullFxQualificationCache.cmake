# SPDX-License-Identifier: AGPL-3.0-only
# Explicit Windows full-FX qualification. This does not select a shipping tag
# or modify the original M9/Beta.1 configuration. Stage the pinned AntiVals
# dependency and atlas separately, as in the existing M9 Windows lane.
foreach(feature IN ITEMS
  ARMIX_NATIVE_ANTIVALS_CANDIDATE
  ARMIX_NATIVE_RAPPSON_CANDIDATE
  ARMIX_NATIVE_HARMONY_V2_CANDIDATE
  ARMIX_NATIVE_ENHANCER_CANDIDATE
  ARMIX_NATIVE_LIMITER_CANDIDATE
  ARMIX_NATIVE_KEYCONTROL_CANDIDATE
  ARMIX_SONKU_NATIVE_GUI_PILOT
  ARMIX_SONKU_APPROVED_P99_MAIN
  ARMIX_IMMERSIB_RELEASE_CANDIDATE)
  set(${feature} ON CACHE BOOL "Explicit WebView full-FX qualification")
endforeach()
foreach(excluded IN ITEMS ARMIX_NATIVE_MIXER_PILOT ARMIX_NATIVE_MIXER_PRIMARY
  ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD ARMIX_M9_BETA_QUALIFICATION ARMIX_M9_PRIVATE_RC)
  set(${excluded} OFF CACHE BOOL "Not part of WebView full-FX qualification")
endforeach()
set(BUILD_TESTING ON CACHE BOOL "Release candidate Windows software qualification")
