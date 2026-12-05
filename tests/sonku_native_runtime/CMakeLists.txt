cmake_minimum_required(VERSION 3.22)
project(SonKuNativeRuntimeQualification VERSION 1.0.0 LANGUAGES C CXX)
if(NOT WIN32)
  message(FATAL_ERROR "This qualification requires actual Windows JUCE window peers")
endif()
if(NOT EXISTS "${JUCE_ROOT}/CMakeLists.txt")
  message(FATAL_ERROR "Set JUCE_ROOT to repository-pinned JUCE 8.0.15 checkout")
endif()
add_subdirectory("${JUCE_ROOT}" juce)
set(ART "${CMAKE_CURRENT_LIST_DIR}/../../assets/fx/sonku-native")
juce_add_binary_data(SonKuQualificationAssets SOURCES
    "${ART}/sonku_v12_pan_slider.png"
    "${ART}/sonku_v12_brushed_graphite.jpg"
    "${ART}/sonku_v12_fastener.svg"
    "${ART}/sonku_v12_listener_preview.png"
    "${ART}/sonku_v12_room_3d.png"
    "${ART}/sonku_v12_speaker_approved.png"
    "${ART}/sonku_thumb.png"
    "${ART}/sonku_knob_reference.png"
    "${ART}/sonku_button_skin.svg"
    "${ART}/sonku_knob_gold_clean.png"
    "${ART}/sonku_button_skin_clean.svg"
    "${ART}/sonku_v12_knob.png"
    "${ART}/flagship-v2/graphite.png"
    "${ART}/flagship-v2/room.png"
    "${ART}/flagship-v2/rotary.png"
    "${ART}/flagship-v2/Inter-SemiBold.otf"
    "${ART}/flagship-v2/Inter-Italic.otf"
    "${ART}/../graphic-eq31/geq31_brushed_metal.jpg"
    "${ART}/photo-v6/transport_idle.png"
    "${ART}/photo-v6/transport_hover.png"
    "${ART}/photo-v6/transport_pressed.png"
    "${ART}/photo-v6/transport_selected.png"
    "${ART}/photo-v6/transport_disabled.png"
    "${ART}/photo-v6/compact_idle.png"
    "${ART}/photo-v6/compact_hover.png"
    "${ART}/photo-v6/compact_pressed.png"
    "${ART}/photo-v6/compact_selected.png"
    "${ART}/photo-v6/compact_disabled.png"
)
juce_add_binary_data(SonKuQualificationInter NAMESPACE ARMixReverbInter HEADER_NAME ARMixReverbInterBinary.h SOURCES "${ART}/../reverb/Inter-Regular.ttf")
juce_add_console_app(SonKuRuntimeQualification PRODUCT_NAME "SonKu Runtime Qualification")
target_sources(SonKuRuntimeQualification PRIVATE ../sonku_native_runtime_test.cpp ../../src/NativeFxWin32Owner.cpp)
target_compile_features(SonKuRuntimeQualification PRIVATE cxx_std_20)
target_compile_definitions(SonKuRuntimeQualification PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(SonKuRuntimeQualification PRIVATE SonKuQualificationAssets SonKuQualificationInter juce::juce_gui_basics juce::juce_audio_processors user32 dwmapi)
enable_testing()
foreach(skin V12 V2)
  add_test(NAME SonKuNativeRuntime${skin} COMMAND SonKuRuntimeQualification "${CMAKE_BINARY_DIR}/evidence/${skin}" ${skin})
endforeach()
set_tests_properties(SonKuNativeRuntimeV12 PROPERTIES ENVIRONMENT "ARSONMIX_SONKU_FLAGSHIP_V2=0" TIMEOUT 120)
set_tests_properties(SonKuNativeRuntimeV2 PROPERTIES ENVIRONMENT "ARSONMIX_SONKU_FLAGSHIP_V2=1" TIMEOUT 120)
