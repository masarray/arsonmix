# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_enhancer_editor REPO)
  file(GLOB V2 CONFIGURE_DEPENDS "${REPO}/assets/fx/enhancer-native/v2/*.png")
  list(FILTER V2 EXCLUDE REGEX "/knob_pointer[.]png$")
  juce_add_binary_data(NativeEnhancerAssets HEADER_NAME NativeEnhancerArtwork.h NAMESPACE NativeEnhancerArtworkBinary SOURCES ${V2})
endfunction()
