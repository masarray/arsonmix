cmake_minimum_required(VERSION 3.22)
project(ArSonMixNativeMixerHardware VERSION 0.1.0 LANGUAGES C CXX)
# Development-only JUCE renderer qualification. No audio engine or WebView.
if(NOT DEFINED JUCE_ROOT)
  message(FATAL_ERROR "Pass the pinned JUCE_ROOT (8.0.15)")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
get_filename_component(REPO "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(ART "${CMAKE_CURRENT_BINARY_DIR}/original-artwork")
add_subdirectory("${JUCE_ROOT}" "${CMAKE_CURRENT_BINARY_DIR}/juce")
include("${REPO}/cmake/NativeMixerArtwork.cmake")
armix_stage_native_mixer_artwork("${REPO}" "${ART}")
juce_add_console_app(ARMixNativeMixerHardwareProbe PRODUCT_NAME "ArSonMix Native Mixer Hardware Probe")
target_sources(ARMixNativeMixerHardwareProbe PRIVATE "${REPO}/tests/native_mixer_hardware_probe.cpp" "${REPO}/tests/native_mixer_fader_probe.cpp" "${REPO}/tests/native_mixer_wire_probe.cpp" "${REPO}/tests/native_mixer_bank_probe.cpp")
target_include_directories(ARMixNativeMixerHardwareProbe PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerHardwareProbe PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeMixerHardwareProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_MIXER_PRIMARY=1)
target_link_libraries(ARMixNativeMixerHardwareProbe PRIVATE NativeMixerArtwork juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags)
enable_testing()
add_test(NAME NativeMixerHardwareSourcePixelsAndAcceptedState COMMAND ARMixNativeMixerHardwareProbe "${CMAKE_CURRENT_BINARY_DIR}/native-hardware.png")

# The static About window has its own tiny visual/lifecycle probe. No mixer bank,
# DSP, device enumeration or full application build is needed.
juce_add_console_app(ARMixNativeAboutProbe PRODUCT_NAME "ArSonMix Native About Probe")
target_sources(ARMixNativeAboutProbe PRIVATE "${REPO}/tests/native_about_probe.cpp")
target_include_directories(ARMixNativeAboutProbe PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeAboutProbe PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeAboutProbe PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_MIXER_PRIMARY=1)
target_link_libraries(ARMixNativeAboutProbe PRIVATE NativeMixerArtwork juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags)
if(WIN32)
  target_sources(ARMixNativeAboutProbe PRIVATE "${REPO}/src/NativeFxWin32Owner.cpp")
  target_link_libraries(ARMixNativeAboutProbe PRIVATE user32 dwmapi comctl32)
endif()
add_test(NAME NativeAboutOwnedWindow COMMAND ARMixNativeAboutProbe "${CMAKE_CURRENT_BINARY_DIR}/native-about-arsonmix.png")

add_executable(ARMixNativeMixerLayoutTest "${REPO}/tests/native_mixer_layout_test.cpp")
target_include_directories(ARMixNativeMixerLayoutTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerLayoutTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerLayoutAndTaper COMMAND ARMixNativeMixerLayoutTest)
add_test(NAME NativeMixerFaderPanel COMMAND ARMixNativeMixerHardwareProbe --fader "${CMAKE_CURRENT_BINARY_DIR}/native-fader-panels.png")

add_executable(ARMixNativeMixerWireMotionTest "${REPO}/tests/native_mixer_wire_motion_test.cpp")
target_include_directories(ARMixNativeMixerWireMotionTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerWireMotionTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerWireMotion COMMAND ARMixNativeMixerWireMotionTest)
add_executable(ARMixFloatingCaptionDragTest "${REPO}/tests/floating_caption_drag_test.cpp")
target_compile_features(ARMixFloatingCaptionDragTest PRIVATE cxx_std_20)
add_test(NAME NativeFloatingCaptionDrag COMMAND ARMixFloatingCaptionDragTest)
add_test(NAME NativeMixerWirePanel COMMAND ARMixNativeMixerHardwareProbe --wire "${CMAKE_CURRENT_BINARY_DIR}/native-wire-panels.png")
add_test(NAME NativeMixerWireBusGesture COMMAND ARMixNativeMixerHardwareProbe --bank --wire-bus-gesture "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerFxRackPointer COMMAND ARMixNativeMixerHardwareProbe --bank --fx-rack-gesture "${CMAKE_CURRENT_BINARY_DIR}")
# Catch falling off a non-void probe at compile time, without changing JUCE flags.
set(PROBE_SOURCES "${REPO}/tests/native_mixer_hardware_probe.cpp" "${REPO}/tests/native_mixer_fader_probe.cpp" "${REPO}/tests/native_mixer_wire_probe.cpp" "${REPO}/tests/native_mixer_layout_test.cpp" "${REPO}/tests/native_mixer_wire_motion_test.cpp")
if(MSVC)
  set_source_files_properties(${PROBE_SOURCES} PROPERTIES COMPILE_OPTIONS "/we4715")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties(${PROBE_SOURCES} PROPERTIES COMPILE_OPTIONS "-Werror=return-type")
endif()

add_test(NAME NativeMixerBankCanonicalProjection COMMAND ARMixNativeMixerHardwareProbe --bank "${CMAKE_CURRENT_BINARY_DIR}/native-mixer-bank.png")
add_test(NAME NativeMixerGainRecess COMMAND ARMixNativeMixerHardwareProbe --bank --gain-well "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerInputPolarity COMMAND ARMixNativeMixerHardwareProbe --bank --input-polarity "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerSoundPadDock COMMAND ARMixNativeMixerHardwareProbe --bank --soundpad "${CMAKE_CURRENT_BINARY_DIR}/native-dock.png")
add_test(NAME NativeMixerCompactRibbon COMMAND ARMixNativeMixerHardwareProbe --bank --compact-ribbon "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerCompactHost COMMAND ARMixNativeMixerHardwareProbe --bank --compact-host "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerSofSendFaceStability COMMAND ARMixNativeMixerHardwareProbe --bank --send-face-stability "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerStripMonitor COMMAND ARMixNativeMixerHardwareProbe --bank --monitor-strip "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerAudioIoMeasuredLayout COMMAND ARMixNativeMixerHardwareProbe --bank --audio-io "${CMAKE_CURRENT_BINARY_DIR}")
add_test(NAME NativeMixerPlayerRibbon COMMAND ARMixNativeMixerHardwareProbe --bank --player-ribbon "${CMAKE_CURRENT_BINARY_DIR}")
if(MSVC)
  set_source_files_properties("${REPO}/tests/native_mixer_bank_probe.cpp" PROPERTIES COMPILE_OPTIONS "/we4715")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  set_source_files_properties("${REPO}/tests/native_mixer_bank_probe.cpp" PROPERTIES COMPILE_OPTIONS "-Werror=return-type;-Werror=dangling-else")
  # Compile the same probe with the legacy Win32 near macro defined, even on Linux.
  set_source_files_properties("${REPO}/tests/native_mixer_bank_probe.cpp" PROPERTIES COMPILE_DEFINITIONS "near=")
endif()

add_executable(ARMixNativeMixerScalarQueueTest "${REPO}/tests/native_mixer_scalar_queue_test.cpp")
target_include_directories(ARMixNativeMixerScalarQueueTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerScalarQueueTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerScalarCoalescing COMMAND ARMixNativeMixerScalarQueueTest)

# Document-only FX commands are independently executable without an audio driver.
add_executable(ARMixNativeMixerOfflineFxTest "${REPO}/tests/native_mixer_offline_fx_test.cpp")
target_include_directories(ARMixNativeMixerOfflineFxTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerOfflineFxTest PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeMixerOfflineFxTest PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(ARMixNativeMixerOfflineFxTest PRIVATE juce::juce_core juce::juce_recommended_config_flags)
add_test(NAME NativeMixerOfflineFxDocumentTransactions COMMAND ARMixNativeMixerOfflineFxTest)

add_executable(ARMixNativeMixerBankNavigationTest "${REPO}/tests/native_mixer_bank_navigation_test.cpp")
target_include_directories(ARMixNativeMixerBankNavigationTest PRIVATE "${REPO}/src/native_mixer")
target_compile_features(ARMixNativeMixerBankNavigationTest PRIVATE cxx_std_20)
add_test(NAME NativeMixerBankNavigation COMMAND ARMixNativeMixerBankNavigationTest)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/mixer-visual")
add_test(NAME NativeMixerVisualFullAndCompact COMMAND ARMixNativeMixerHardwareProbe --bank --mixer-visual "${CMAKE_CURRENT_BINARY_DIR}/mixer-visual")
add_test(NAME NativeMixerWireSnapBeforeRelease COMMAND ARMixNativeMixerHardwareProbe --bank --wire-snap "${CMAKE_CURRENT_BINARY_DIR}/mixer-visual")
add_test(NAME NativeMixerReceiverWireLevel COMMAND ARMixNativeMixerHardwareProbe --bank --wire-level "${CMAKE_CURRENT_BINARY_DIR}/mixer-visual/wire-level.png")
add_test(NAME NativeMixerFxPowerDoesNotFlicker COMMAND ARMixNativeMixerHardwareProbe --bank --fx-power-stability "${CMAKE_CURRENT_BINARY_DIR}/mixer-visual")

add_test(NAME NativePlayerPrismParity COMMAND ARMixNativeMixerHardwareProbe --bank --player-prism "${CMAKE_CURRENT_BINARY_DIR}")

juce_add_console_app(ARMixNativeLegacyFxRackTest PRODUCT_NAME "ArSonMix Native Legacy FX Rack Test")
target_sources(ARMixNativeLegacyFxRackTest PRIVATE "${REPO}/tests/native_de_ezzer_editor_test.cpp")
target_compile_features(ARMixNativeLegacyFxRackTest PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeLegacyFxRackTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_MIXER_PRIMARY=1)
target_link_libraries(ARMixNativeLegacyFxRackTest PRIVATE NativeMixerArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME NativeDeEzzerRackEditor COMMAND ARMixNativeLegacyFxRackTest "${CMAKE_CURRENT_BINARY_DIR}/de-ezzer-native.png")
add_test(NAME NativeAutoDuckerRackEditor COMMAND ARMixNativeLegacyFxRackTest --ducker "${CMAKE_CURRENT_BINARY_DIR}/auto-ducker-native.png")
add_test(NAME NativeMixerOfflineWireDocument COMMAND ARMixNativeLegacyFxRackTest --offline-wire-document)

include("${REPO}/cmake/NativeEnhancerArtwork.cmake")
armix_enable_native_enhancer_editor("${REPO}")
juce_add_console_app(ARMixNativeEnhancerEditorTest PRODUCT_NAME "Native Enhancer Editor")
target_compile_features(ARMixNativeEnhancerEditorTest PRIVATE cxx_std_20)
target_sources(ARMixNativeEnhancerEditorTest PRIVATE "${REPO}/tests/native_enhancer_editor_test.cpp")
if(WIN32)
  target_sources(ARMixNativeEnhancerEditorTest PRIVATE "${REPO}/src/NativeFxWin32Owner.cpp")
  target_link_libraries(ARMixNativeEnhancerEditorTest PRIVATE user32 dwmapi comctl32)
  target_compile_definitions(ARMixNativeEnhancerEditorTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
endif()
target_compile_definitions(ARMixNativeEnhancerEditorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_ENHANCER_EDITOR=1)
target_link_libraries(ARMixNativeEnhancerEditorTest PRIVATE NativeEnhancerAssets NativeMixerArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME NativeEnhancerEditor COMMAND ARMixNativeEnhancerEditorTest "${CMAKE_CURRENT_BINARY_DIR}/enhancer-native.png")

include("${REPO}/cmake/NativeLimiterArtwork.cmake")
armix_enable_native_limiter_editor("${REPO}")
juce_add_console_app(ARMixNativeLimiterEditorTest PRODUCT_NAME "Native Limiter Editor")
target_compile_features(ARMixNativeLimiterEditorTest PRIVATE cxx_std_20)
target_sources(ARMixNativeLimiterEditorTest PRIVATE "${REPO}/tests/native_limiter_editor_test.cpp")
target_compile_definitions(ARMixNativeLimiterEditorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_LIMITER_EDITOR=1)
target_link_libraries(ARMixNativeLimiterEditorTest PRIVATE NativeLimiterAssets NativeMixerArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME NativeLimiterEditor COMMAND ARMixNativeLimiterEditorTest "${CMAKE_CURRENT_BINARY_DIR}/limiter-native.png")

include("${REPO}/cmake/NativeKeyControlArtwork.cmake")
armix_enable_native_key_control_editor("${REPO}")
juce_add_console_app(ARMixNativeKeyControlEditorTest PRODUCT_NAME "Native KeyControl Editor")
target_compile_features(ARMixNativeKeyControlEditorTest PRIVATE cxx_std_20)
target_sources(ARMixNativeKeyControlEditorTest PRIVATE "${REPO}/tests/native_key_control_editor_test.cpp")
target_compile_definitions(ARMixNativeKeyControlEditorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_KEYCONTROL_EDITOR=1)
target_link_libraries(ARMixNativeKeyControlEditorTest PRIVATE NativeKeyControlAssets juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME NativeKeyControlEditor COMMAND ARMixNativeKeyControlEditorTest "${CMAKE_CURRENT_BINARY_DIR}/key-control-native.png")

include("${REPO}/cmake/NativeAntiNoizArtwork.cmake")
armix_enable_native_anti_noiz_editor("${REPO}")
juce_add_console_app(ARMixNativeAntiNoizEditorTest PRODUCT_NAME "Native Anti Noiz Editor")
target_compile_features(ARMixNativeAntiNoizEditorTest PRIVATE cxx_std_20)
target_sources(ARMixNativeAntiNoizEditorTest PRIVATE "${REPO}/tests/native_anti_noiz_editor_test.cpp")
target_compile_definitions(ARMixNativeAntiNoizEditorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_ANTI_NOIZ_EDITOR=1)
target_link_libraries(ARMixNativeAntiNoizEditorTest PRIVATE NativeAntiNoizAssets NativeMixerArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME NativeAntiNoizEditor COMMAND ARMixNativeAntiNoizEditorTest "${CMAKE_CURRENT_BINARY_DIR}/anti-noiz-native.png")

include("${REPO}/cmake/NativeLegacyHarmonyArtwork.cmake")
armix_enable_native_legacy_harmony_editor("${REPO}")
juce_add_console_app(ARMixLegacyHarmonyNativeEditorTest PRODUCT_NAME "Native Legacy Harmonice Editor")
target_compile_features(ARMixLegacyHarmonyNativeEditorTest PRIVATE cxx_std_20)
target_sources(ARMixLegacyHarmonyNativeEditorTest PRIVATE "${REPO}/tests/legacy_harmony_native_editor_test.cpp")
target_compile_definitions(ARMixLegacyHarmonyNativeEditorTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_NATIVE_LEGACY_HARMONY_EDITOR=1)
target_link_libraries(ARMixLegacyHarmonyNativeEditorTest PRIVATE NativeLegacyHarmonyAssets NativeMixerArtwork juce::juce_audio_processors juce::juce_recommended_config_flags)
add_test(NAME LegacyHarmonyNativeEditor COMMAND ARMixLegacyHarmonyNativeEditorTest "${CMAKE_CURRENT_BINARY_DIR}/harmonice-native.png")

# The canonical registry also links unrelated registered FX (Reverb-Sis).
add_library(ARMixDetachedFxArVerb STATIC "${REPO}/third_party/arsonverb/src/Reverb.cpp"
  "${REPO}/third_party/arsonverb/src/Presets.cpp" "${REPO}/third_party/arsonverb/src/arverb_c.cpp")
target_include_directories(ARMixDetachedFxArVerb PRIVATE "${REPO}/third_party/arsonverb/include")
target_compile_features(ARMixDetachedFxArVerb PRIVATE cxx_std_17)
target_compile_definitions(ARMixDetachedFxArVerb PRIVATE ARVERB_BUILD_VERSION="1.0.1")
juce_add_console_app(ARMixDetachedBuiltInFxTest PRODUCT_NAME "Offline built-in FX .smix")
target_compile_features(ARMixDetachedBuiltInFxTest PRIVATE cxx_std_20)
target_sources(ARMixDetachedBuiltInFxTest PRIVATE "${REPO}/tests/native_detached_builtin_fx_test.cpp")
target_compile_definitions(ARMixDetachedBuiltInFxTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
  ARMIX_NATIVE_LEGACY_HARMONY_EDITOR=1 ARMIX_NATIVE_KEYCONTROL_EDITOR=1 ARMIX_NATIVE_LIMITER_EDITOR=1
  ARMIX_NATIVE_ENHANCER_EDITOR=1 ARMIX_NATIVE_ANTI_NOIZ_EDITOR=1 ARMIX_NATIVE_KEYCONTROL_CANDIDATE=1
  ARMIX_NATIVE_LIMITER_CANDIDATE=1 ARMIX_NATIVE_ENHANCER_CANDIDATE=1 ARMIX_CAPTION_BUTTON_ONLY=1)
target_link_libraries(ARMixDetachedBuiltInFxTest PRIVATE NativeLegacyHarmonyAssets NativeKeyControlAssets
  NativeLimiterAssets NativeEnhancerAssets NativeAntiNoizAssets NativeMixerArtwork ARMixDetachedFxArVerb
  juce::juce_audio_processors juce::juce_cryptography juce::juce_recommended_config_flags)
add_test(NAME NativeDetachedBuiltInFxSmix COMMAND ARMixDetachedBuiltInFxTest)

# Actual JUCE pointer -> accepted PCM edit and graph raster, in the same runner.
juce_add_binary_data(ARMixTitaniumEqArtwork HEADER_NAME NativeTitaniumEqAssets.h
  NAMESPACE NativeTitaniumEqAssets SOURCES
  "${REPO}/assets/fx/titanium-eq/eq_knob.png"
  "${REPO}/assets/fx/titanium-eq/eq_brushed.jpg"
  "${REPO}/assets/fx/titanium-eq/eq_power.svg")
add_executable(ARMixTitaniumEqProbe "${REPO}/tests/native_titanium_eq_probe.cpp"
  "${REPO}/src/NativeTitaniumEqEditor.cpp")
target_compile_features(ARMixTitaniumEqProbe PRIVATE cxx_std_20)
target_compile_definitions(ARMixTitaniumEqProbe PRIVATE ARMIX_NATIVE_TITANIUM_EQ=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixTitaniumEqProbe PRIVATE ARMixTitaniumEqArtwork NativeMixerArtwork
  juce::juce_gui_basics juce::juce_audio_processors)
add_test(NAME TitaniumEqNativeFactoryAndAtomicBank
  COMMAND ARMixTitaniumEqProbe "${CMAKE_CURRENT_BINARY_DIR}/peq-native.png")

# Render the approved Throw assets via the actual native popup in both states.
set(THROW_ART "${REPO}/assets/fx/vocal-throw-afterglow")
juce_add_binary_data(NativeVocalThrowArtwork SOURCES
  "${THROW_ART}/vt6-chassis.png" "${THROW_ART}/vt6-engraved-title.png"
  "${THROW_ART}/vt6-series-label.png" "${THROW_ART}/vt6-throw-chrome.png"
  "${THROW_ART}/vt6-throw-plunger.png" "${THROW_ART}/vt6-throw-lettering.png"
  "${THROW_ART}/vt6-throw-lettering-lit.png" "${THROW_ART}/vt6-throw-ring-lit.png"
  "${THROW_ART}/vt6-mix-rotor.png" "${THROW_ART}/vt6-lcd-glass.png")
add_executable(ARMixNativeVocalThrowTest "${REPO}/tests/native_vocal_throw_raster_test.cpp")
target_compile_features(ARMixNativeVocalThrowTest PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeVocalThrowTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ARMixNativeVocalThrowTest PRIVATE NativeVocalThrowArtwork juce::juce_audio_processors)
add_test(NAME VocalThrowNativeActiveAndBypass
  COMMAND ARMixNativeVocalThrowTest "${CMAKE_CURRENT_BINARY_DIR}")

# Verify the actual persistent Assistant HWND, independently of audio/CEF.
juce_add_console_app(ARMixNativeAssistantVisibilityTest PRODUCT_NAME "Native Assistant Visibility")
target_sources(ARMixNativeAssistantVisibilityTest PRIVATE "${REPO}/tests/native_assistant_visibility_test.cpp")
target_compile_features(ARMixNativeAssistantVisibilityTest PRIVATE cxx_std_20)
target_compile_definitions(ARMixNativeAssistantVisibilityTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(ARMixNativeAssistantVisibilityTest PRIVATE NativeMixerArtwork juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags)
if(WIN32)
  target_sources(ARMixNativeAssistantVisibilityTest PRIVATE "${REPO}/src/NativeFxWin32Owner.cpp")
  target_link_libraries(ARMixNativeAssistantVisibilityTest PRIVATE user32 dwmapi comctl32)
endif()
add_test(NAME NativeAssistantVisibility COMMAND ARMixNativeAssistantVisibilityTest)
