juce_add_plugin(RuntimeVst3Fixture COMPANY_NAME "ArSonMix Test"
  PLUGIN_MANUFACTURER_CODE ArMx PLUGIN_CODE RvFx BUNDLE_ID org.arsonmix.test.runtimefx
  FORMATS VST3 PRODUCT_NAME "RuntimeVst3Fixture dearVR PRO 2"
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(RuntimeVst3Fixture PRIVATE "${CMAKE_CURRENT_LIST_DIR}/runtime_vst3_fixture.cpp")
target_compile_definitions(RuntimeVst3Fixture PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(RuntimeVst3Fixture PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
juce_add_console_app(runtime_vst3_process_test PRODUCT_NAME "ArSonMix isolated VST3 test")
target_sources(runtime_vst3_process_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/runtime_vst3_process_test.cpp")
target_compile_definitions(runtime_vst3_process_test PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(runtime_vst3_process_test PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags ole32)
add_dependencies(runtime_vst3_process_test RuntimeVst3Fixture_VST3)
# JUCE bundle name is the target PRODUCT_NAME, not the DLL binary path.
# The real slow-editor fixture crosses the production 15s deadline.
if(TARGET ARMixConsole)
  # Full Windows qualification exercises the shipped executable's worker
  # dispatch; the fixture runner still prepares plugin state in its own child.
  add_dependencies(runtime_vst3_process_test ARMixConsole)
  add_test(NAME ProductVst3RuntimeProcessStateHangCrash
    COMMAND runtime_vst3_process_test "$<TARGET_FILE_DIR:RuntimeVst3Fixture_VST3>/../.." "$<TARGET_FILE:ARMixConsole>")
  set_tests_properties(ProductVst3RuntimeProcessStateHangCrash PROPERTIES TIMEOUT 110)
else()
  add_test(NAME RealVst3RuntimeProcessStateHangCrash
    COMMAND runtime_vst3_process_test "$<TARGET_FILE_DIR:RuntimeVst3Fixture_VST3>/../..")
  set_tests_properties(RealVst3RuntimeProcessStateHangCrash PROPERTIES TIMEOUT 110)
endif()
