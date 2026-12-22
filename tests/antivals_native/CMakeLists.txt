cmake_minimum_required(VERSION 3.25)
project(ArSonMixAntiValsNativeProbe VERSION 0.1.0 LANGUAGES C CXX)
# PowerShell paths may contain backslashes; normalize before adding sources.
file(TO_CMAKE_PATH "${ANTIVALS_ROOT}" ANTIVALS_ROOT)
file(TO_CMAKE_PATH "${ANTIVALS_UI_DIR}" ANTIVALS_UI_DIR)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
execute_process(COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../../scripts/patch_juce_vst3_waveshell.py" --juce-root "${JUCE_ROOT}" RESULT_VARIABLE rc)
if(NOT rc EQUAL 0)
  message(FATAL_ERROR "Production JUCE patch rejected")
endif()
add_subdirectory("${JUCE_ROOT}" "${CMAKE_BINARY_DIR}/juce")
juce_add_console_app(ARMixAntiValsNativeProbe PRODUCT_NAME "ArSonMix AntiVals Native Probe")
target_sources(ARMixAntiValsNativeProbe PRIVATE native_probe.cpp)
target_compile_definitions(ARMixAntiValsNativeProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(ARMixAntiValsNativeProbe PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
include(../../cmake/AntiValsNative.cmake)
armix_enable_native_antivals(ARMixAntiValsNativeProbe)
# Direct GDI+ raster evidence at the actual compact viewport, without another
# JUCE application or VST3 SDK. Uses the same generated/embedded atlas.
if(WIN32)
  add_executable(ARMixAntiValsRasterProbe
    "${ANTIVALS_ROOT}/plugin/ui_render_test.cpp"
    "${ANTIVALS_ROOT}/plugin/ui_surface.cpp"
    "${CMAKE_CURRENT_BINARY_DIR}/antivals-ARMixAntiValsNativeProbe.rc")
  target_compile_features(ARMixAntiValsRasterProbe PRIVATE cxx_std_20)
  target_include_directories(ARMixAntiValsRasterProbe PRIVATE "${ANTIVALS_ROOT}" "${ANTIVALS_UI_DIR}")
  target_link_libraries(ARMixAntiValsRasterProbe PRIVATE gdiplus shlwapi gdi32 user32 ole32)
endif()
