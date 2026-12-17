# SPDX-License-Identifier: AGPL-3.0-only
cmake_minimum_required(VERSION 3.22)
project(ArSonMixGeq31SpectrumRaster VERSION 0.1.0 LANGUAGES C CXX)
if(NOT DEFINED JUCE_ROOT)
  message(FATAL_ERROR "Set JUCE_ROOT to the repository's pinned JUCE")
endif()
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
add_subdirectory("${JUCE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/juce")
# Use only the exact three app font binaries, not the unrelated reverb artwork.
juce_add_binary_data(Geq31RasterInter NAMESPACE ARMixReverbInter
    HEADER_NAME ARMixReverbInterBinary.h SOURCES
    "${REPO}/assets/fx/reverb/Inter-Regular.ttf"
    "${REPO}/assets/fx/sonku-native/flagship-v2/Inter-SemiBold.otf"
    "${REPO}/assets/fx/sonku-native/flagship-v2/Inter-Italic.otf")
juce_add_binary_data(Geq31RasterArtwork SOURCES
    "${REPO}/assets/fx/graphic-eq31/slider_eq_grp.svg"
    "${REPO}/assets/fx/graphic-eq31/geq31_knob_black.png"
    "${REPO}/assets/fx/graphic-eq31/geq31_brushed_metal.jpg")
juce_add_console_app(ARMixGraphicEq31SpectrumRaster PRODUCT_NAME "GEQ31 Spectrum raster probe")
target_sources(ARMixGraphicEq31SpectrumRaster PRIVATE "${REPO}/tests/graphic_eq31_spectrum_raster.cpp")
target_compile_features(ARMixGraphicEq31SpectrumRaster PRIVATE cxx_std_20)
target_compile_definitions(ARMixGraphicEq31SpectrumRaster PRIVATE
    ARMIX_GEQ31_VECTOR_ASSET=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixGraphicEq31SpectrumRaster PRIVATE Geq31RasterArtwork
    Geq31RasterInter juce::juce_audio_processors juce::juce_recommended_config_flags)
if(WIN32)
  target_compile_definitions(ARMixGraphicEq31SpectrumRaster PRIVATE NOMINMAX _WIN32_WINNT=0x0A00 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_sources(ARMixGraphicEq31SpectrumRaster PRIVATE "${REPO}/src/NativeFxWin32Owner.cpp")
  target_link_libraries(ARMixGraphicEq31SpectrumRaster PRIVATE user32 gdi32 dwmapi comctl32)
endif()
enable_testing()
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/geq31-raster")
add_test(NAME NativeGEQ31SpectrumRaster COMMAND ARMixGraphicEq31SpectrumRaster
    "${CMAKE_CURRENT_BINARY_DIR}/geq31-raster")
