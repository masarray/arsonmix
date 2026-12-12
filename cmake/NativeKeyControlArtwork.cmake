# SPDX-License-Identifier: AGPL-3.0-only
function(armix_enable_native_key_control_editor REPO)
  juce_add_binary_data(NativeKeyControlAssets HEADER_NAME NativeKeyControlArtwork.h NAMESPACE NativeKeyControlArtworkBinary
    SOURCES "${REPO}/assets/fx/key-control/key_v61_face.png")
endfunction()
