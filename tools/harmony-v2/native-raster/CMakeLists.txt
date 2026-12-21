cmake_minimum_required(VERSION 3.22)
project(ArSonMixHarmonyV2Raster VERSION 1.0.0 LANGUAGES C CXX)
enable_testing()

set(JUCE_ROOT "" CACHE PATH "Existing pinned JUCE checkout")
if(NOT EXISTS "${JUCE_ROOT}/CMakeLists.txt")
  message(FATAL_ERROR "Set JUCE_ROOT to the existing pinned JUCE checkout")
endif()
add_subdirectory("${JUCE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/juce" EXCLUDE_FROM_ALL)

set(art "${CMAKE_CURRENT_SOURCE_DIR}/../../../assets/fx/harmony-v2")
juce_add_binary_data(ARMixHarmonyV2RasterArtwork SOURCES
  "${art}/hv2_knob_pitch.png"
  "${art}/hv2_knob_small.png"
  "${art}/hv4_machined_cap.png")

juce_add_console_app(ARMixHarmonyV2NativeTests PRODUCT_NAME "Harmony V2 Native Adapter and Editor")
target_sources(ARMixHarmonyV2NativeTests PRIVATE ../verify_native.cpp)
target_compile_features(ARMixHarmonyV2NativeTests PRIVATE cxx_std_20)
target_compile_definitions(ARMixHarmonyV2NativeTests PRIVATE
  ARMIX_HARMONY_V2_NATIVE_EDITOR=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixHarmonyV2NativeTests PRIVATE
  ARMixHarmonyV2RasterArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME HarmonyV2NativeAdapterAndEditor COMMAND ARMixHarmonyV2NativeTests)

# Match the app test's actual retained factory -> channel FX -> music PCM seam.
juce_add_console_app(ARMixHarmonyV2MusicBankTests PRODUCT_NAME "Harmony V2 Music Channel PCM")
target_sources(ARMixHarmonyV2MusicBankTests PRIVATE ../../../tests/harmony_music_bank_test.cpp)
target_compile_features(ARMixHarmonyV2MusicBankTests PRIVATE cxx_std_20)
target_compile_definitions(ARMixHarmonyV2MusicBankTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixHarmonyV2MusicBankTests PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME HarmonyV2MusicSourceBank COMMAND ARMixHarmonyV2MusicBankTests)
