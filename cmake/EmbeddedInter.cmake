# SPDX-License-Identifier: AGPL-3.0-only
# Same checked-in, OFL-licensed Inter weights in app and native raster probes.
function(armix_embed_inter REPO)
  if(NOT TARGET ARMixReverbInterFont)
    juce_add_binary_data(ARMixReverbInterFont
      NAMESPACE ARMixReverbInter
      HEADER_NAME ARMixReverbInterBinary.h
      SOURCES "${REPO}/assets/fx/reverb/Inter-Regular.ttf"
              "${REPO}/assets/fx/sonku-native/flagship-v2/Inter-SemiBold.otf"
              "${REPO}/assets/fx/sonku-native/flagship-v2/Inter-Italic.otf"
              "${REPO}/assets/fx/alosis/alosis_knob.png"
              "${REPO}/assets/fx/alosis/alosis_wordmark.png"
              "${REPO}/assets/fx/alosis/alosis_cabinet.png"
              "${REPO}/assets/fx/alosis/alosis_header.png"
              "${REPO}/assets/fx/alosis/alosis_footer_grain.png"
              "${REPO}/assets/fx/alosis/alosis_faceplate.svg"
              "${REPO}/assets/fx/alosis/alosis_footer.svg"
              "${REPO}/assets/fx/alosis/alosis_predelay_housing.svg"
              "${REPO}/assets/fx/alosis/alosis_width_housing.svg"
              "${REPO}/assets/lms/dlms-v71-brushed.png")
  endif()
endfunction()
