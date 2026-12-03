cmake_minimum_required(VERSION 3.22)
project(ArSonMixNativeMixerHardware VERSION 0.1.0 LANGUAGES C CXX)
# Development-only JUCE renderer qualification. No audio engine or WebView.
if(NOT DEFINED JUCE_ROOT)
  message(FATAL_ERROR "Pass the pinned JUCE_ROOT (8.0.15)")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ART "${CMAKE_CURRENT_BINARY_DIR}/original-artwork")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${REPO}/scripts/stage_native_mixer_artwork.py" --out "${ART}"
                RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  message(FATAL_ERROR "Original artwork staging failed")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${REPO}/scripts/stage_native_mixer_artwork.py"
  "${REPO}/scripts/compose_operator_ux.py"
  "${REPO}/design-references/native-svg-mixer/assets.json"
  "${REPO}/site/preview-v2/assets/mixer-hardware-artwork.css"
  "${REPO}/site/preview-v2/assets/mixer-gain-knob-brushed-steel.png"
  "${REPO}/site/preview-buttons/assets/mixer-keys-thin-flat-v9-approved-off-shadow-57x30.png"
  "${REPO}/site/preview-buttons/assets/mixer-keys-thin-flat-v9-pfl-font-matched-57x30.png"
  "${REPO}/site/preview-v2/index.html")
add_subdirectory("${JUCE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/juce")
juce_add_binary_data(NativeMixerArtwork NAMESPACE NativeMixerArtworkBinary
  HEADER_NAME NativeMixerArtworkBinary.h SOURCES
  "${ART}/keys.png" "${ART}/pfl.png" "${ART}/silver.png" "${ART}/rose.png"
  "${ART}/pan.png" "${ART}/gain.png" "${ART}/grain.png" "${ART}/route.svg" "${ART}/fx.svg")
juce_add_console_app(ARMixNativeMixerHardwareProbe PRODUCT_NAME "ArSonMix Native Mixer Hardware Probe")
target_sources(ARMixNativeMixerHardwareProbe PRIVATE "${REPO}/tests/native_mixer_hardware_probe.cpp" "${REPO}/tests/native_mixer_fader_probe.cpp" "${REPO}/tests/native_mixer_wire_probe.cpp" "${REPO}/tests/native_mixer_bank_probe.cpp")
target_include_directories(ARMixNativeMixerHardwareProbe PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerHardwareProbe PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeMixerHardwareProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixNativeMixerHardwareProbe PRIVATE NativeMixerArtwork juce::juce_gui_basics juce::juce_recommended_config_flags)
enable_testing()
add_test(NAME NativeMixerHardwareSourcePixelsAndAcceptedState COMMAND ARMixNativeMixerHardwareProbe "${CMAKE_CURRENT_BINARY_DIR}/native-hardware.png")

add_executable(ARMixNativeMixerLayoutTest "${REPO}/tests/native_mixer_layout_test.cpp")
target_include_directories(ARMixNativeMixerLayoutTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerLayoutTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerLayoutAndTaper COMMAND ARMixNativeMixerLayoutTest)
add_test(NAME NativeMixerFaderPanel COMMAND ARMixNativeMixerHardwareProbe --fader "${CMAKE_CURRENT_BINARY_DIR}/native-fader-panels.png")

add_executable(ARMixNativeMixerWireMotionTest "${REPO}/tests/native_mixer_wire_motion_test.cpp")
target_include_directories(ARMixNativeMixerWireMotionTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerWireMotionTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerWireMotion COMMAND ARMixNativeMixerWireMotionTest)
add_test(NAME NativeMixerWirePanel COMMAND ARMixNativeMixerHardwareProbe --wire "${CMAKE_CURRENT_BINARY_DIR}/native-wire-panels.png")
# Catch falling off a non-void probe at compile time, without changing JUCE flags.
set(PROBE_SOURCES "${REPO}/tests/native_mixer_hardware_probe.cpp" "${REPO}/tests/native_mixer_fader_probe.cpp" "${REPO}/tests/native_mixer_wire_probe.cpp" "${REPO}/tests/native_mixer_layout_test.cpp" "${REPO}/tests/native_mixer_wire_motion_test.cpp")
if(MSVC)
  set_source_files_properties(${PROBE_SOURCES} PROPERTIES COMPILE_OPTIONS "/we4715")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(${PROBE_SOURCES} PROPERTIES COMPILE_OPTIONS "-Werror=return-type")
endif()

add_test(NAME NativeMixerBankCanonicalProjection COMMAND ARMixNativeMixerHardwareProbe --bank "${CMAKE_CURRENT_BINARY_DIR}/native-mixer-bank.png")
if(MSVC)
  set_source_files_properties("${REPO}/tests/native_mixer_bank_probe.cpp" PROPERTIES COMPILE_OPTIONS "/we4715")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties("${REPO}/tests/native_mixer_bank_probe.cpp" PROPERTIES COMPILE_OPTIONS "-Werror=return-type")
endif()
