cmake_minimum_required(VERSION 3.24)
project(ArSonMixCefStereoProbe LANGUAGES C CXX)
if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "This standalone probe requires Windows MSVC x64.")
endif()
set(USE_SANDBOX ON CACHE BOOL "Require sandbox bootstrap" FORCE)
# CEF's import macro re-parses library paths, so native backslashes
# would be treated as CMake escapes (e.g. D:\a). Keep the SDK immutable.
string(REPLACE "\\" "/" CEF_ROOT "${CEF_ROOT}")
list(PREPEND CMAKE_MODULE_PATH "${CEF_ROOT}/cmake")
find_package(CEF REQUIRED)
add_subdirectory("${CEF_LIBCEF_DLL_WRAPPER_PATH}" libcef_dll_wrapper)
ADD_LOGICAL_TARGET(cef_lib "${CEF_LIB_DEBUG}" "${CEF_LIB_RELEASE}")
add_library(browser_probe SHARED cef_stereo_probe_win.cpp)
SET_LIBRARY_TARGET_PROPERTIES(browser_probe)
set_target_properties(browser_probe PROPERTIES OUTPUT_NAME client)
target_compile_features(browser_probe PRIVATE cxx_std_20)
target_link_libraries(browser_probe PRIVATE cef_lib libcef_dll_wrapper ${CEF_STANDARD_LIBS})
COPY_FILES(browser_probe "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "$<TARGET_FILE_DIR:browser_probe>")
COPY_FILES(browser_probe "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "$<TARGET_FILE_DIR:browser_probe>")
# The stock bootstrap looks for a DLL matching its executable basename.
# Renaming the pinned launcher does not modify its bytes or sandbox.
add_custom_command(TARGET browser_probe POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CEF_BINARY_DIR}/bootstrap.exe" "$<TARGET_FILE_DIR:browser_probe>/client.exe"
  VERBATIM)


add_executable(stereo_contract stereo_probe_test.cpp)
target_compile_features(stereo_contract PRIVATE cxx_std_20)
enable_testing()
add_test(NAME stereo_contract COMMAND stereo_contract)

add_executable(browser_pcm_contract browser_pcm_source_test.cpp)
target_compile_features(browser_pcm_contract PRIVATE cxx_std_20)
add_test(NAME browser_pcm_contract COMMAND browser_pcm_contract)

add_executable(browser_ipc_receiver browser_ipc_receiver_win.cpp)
target_compile_features(browser_ipc_receiver PRIVATE cxx_std_20)
target_link_libraries(browser_ipc_receiver PRIVATE ole32)

# Product runtime uses the same pinned sandbox bootstrap, not the test client.
add_library(browser_workspace SHARED cef_workspace_win.cpp)
SET_LIBRARY_TARGET_PROPERTIES(browser_workspace)
set_target_properties(browser_workspace PROPERTIES OUTPUT_NAME ArSonBrowser)
target_compile_features(browser_workspace PRIVATE cxx_std_20)
option(ARMIX_CEF_PREARM_QUALIFICATION "Qualify the pinned patched CEF audio runtime (not a production package)" OFF)
if(ARMIX_CEF_PREARM_QUALIFICATION)
  target_compile_definitions(browser_workspace PRIVATE ARMIX_CEF_PREARM_QUALIFICATION=1)
endif()
target_link_libraries(browser_workspace PRIVATE cef_lib libcef_dll_wrapper ${CEF_STANDARD_LIBS})
set(ARMIX_BROWSER_AD_FILTER_LIB "" CACHE FILEPATH "Optional tested Rust staticlib for BrowserRuntime FIELD")
option(ARMIX_BROWSER_DOCUMENT_FILTER "Opt-in CEF document CSS qualification" OFF)
option(ARMIX_BROWSER_BRAVE_STANDARD "Require classified Standard profile in production companion" OFF)
if(ARMIX_BROWSER_BRAVE_STANDARD AND NOT ARMIX_BROWSER_DOCUMENT_FILTER)
  message(FATAL_ERROR "Brave Standard requires the document filter and classified Rust profile.")
endif()
if(ARMIX_BROWSER_BRAVE_STANDARD)
  target_compile_definitions(browser_workspace PRIVATE ARMIX_BROWSER_BRAVE_STANDARD=1)
endif()
if(ARMIX_BROWSER_DOCUMENT_FILTER AND NOT ARMIX_BROWSER_AD_FILTER_LIB)
  message(FATAL_ERROR "Document CSS qualification requires the reviewed Rust filter library.")
endif()
if(ARMIX_BROWSER_DOCUMENT_FILTER)
  target_compile_definitions(browser_workspace PRIVATE ARMIX_BROWSER_DOCUMENT_FILTER=1)
endif()
if(ARMIX_BROWSER_AD_FILTER_LIB)
  if(ARMIX_CEF_PREARM_QUALIFICATION OR NOT EXISTS "${ARMIX_BROWSER_AD_FILTER_LIB}")
    message(FATAL_ERROR "Ad filter requires the stock CEF FIELD and an exact Rust staticlib.")
  endif()
  target_compile_definitions(browser_workspace PRIVATE ARMIX_BROWSER_AD_FILTER=1)
  target_link_libraries(browser_workspace PRIVATE "${ARMIX_BROWSER_AD_FILTER_LIB}"
    advapi32 bcrypt dbghelp kernel32 ntdll synchronization userenv ws2_32)
endif()
COPY_FILES(browser_workspace "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "$<TARGET_FILE_DIR:browser_workspace>")
COPY_FILES(browser_workspace "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "$<TARGET_FILE_DIR:browser_workspace>")
add_custom_command(TARGET browser_workspace POST_BUILD
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${CEF_BINARY_DIR}/bootstrap.exe" "$<TARGET_FILE_DIR:browser_workspace>/ArSonBrowser.exe"
  VERBATIM)

add_executable(browser_workspace_smoke browser_workspace_smoke_win.cpp)
target_compile_features(browser_workspace_smoke PRIVATE cxx_std_20)
if(ARMIX_BROWSER_BRAVE_STANDARD)
  target_compile_definitions(browser_workspace_smoke PRIVATE ARMIX_BROWSER_BRAVE_STANDARD=1)
endif()
if(ARMIX_BROWSER_DOCUMENT_FILTER)
  target_compile_definitions(browser_workspace_smoke PRIVATE ARMIX_BROWSER_DOCUMENT_FILTER=1)
endif()
target_link_libraries(browser_workspace_smoke PRIVATE ole32)

add_executable(resume_tone_detector_test resume_tone_detector_test.cpp)
target_compile_features(resume_tone_detector_test PRIVATE cxx_std_20)
add_test(NAME resume_tone_detector COMMAND resume_tone_detector_test)

add_executable(browser_viewport_resources_test ../../tests/browser_viewport_resources_test.cpp)
target_compile_features(browser_viewport_resources_test PRIVATE cxx_std_20)
add_test(NAME browser_viewport_resources COMMAND browser_viewport_resources_test)
