cmake_minimum_required(VERSION 3.22)
project(ArSonMixRuntimeVst3Test VERSION 1.0.0 LANGUAGES C CXX)
if(NOT WIN32 OR NOT DEFINED JUCE_ROOT)
  message(FATAL_ERROR "Windows and pinned JUCE_ROOT required")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
add_subdirectory("${JUCE_ROOT}" "${CMAKE_BINARY_DIR}/juce")
enable_testing()
include("${CMAKE_CURRENT_LIST_DIR}/targets.cmake")

# Reuse this scoped Windows JUCE environment for the catalog's real
# subprocess/cancellation/availability regression. Full app CMake already
# defines the equivalent target; this CMake is standalone only.
juce_add_console_app(ARMixPluginCatalogTests PRODUCT_NAME "ArSonMix Native Plugin Catalog Tests")
target_sources(ARMixPluginCatalogTests PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/../plugin_catalog_persistence_test.cpp")
target_link_libraries(ARMixPluginCatalogTests PRIVATE
    juce::juce_audio_processors juce::juce_cryptography juce::juce_events
    juce::juce_recommended_config_flags ole32)
target_compile_definitions(ARMixPluginCatalogTests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_compile_features(ARMixPluginCatalogTests PRIVATE cxx_std_20)
add_test(NAME NativePluginCatalogScanFolderPersistence COMMAND ARMixPluginCatalogTests)
set_tests_properties(NativePluginCatalogScanFolderPersistence PROPERTIES TIMEOUT 150)
