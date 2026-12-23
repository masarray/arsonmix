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
option(ARMIX_BROWSER_NETWORK_PRIVACY "Qualification only: independent third-party ad request filter" OFF)
if(ARMIX_BROWSER_NETWORK_PRIVACY)
  if(ARMIX_BROWSER_AD_FILTER_LIB OR ARMIX_BROWSER_DOCUMENT_FILTER OR ARMIX_BROWSER_BRAVE_STANDARD OR ARMIX_CEF_PREARM_QUALIFICATION)
    message(FATAL_ERROR "Network privacy qualification requires an unmodified standard CEF profile.")
  endif()
  target_compile_definitions(browser_workspace PRIVATE ARMIX_BROWSER_NETWORK_PRIVACY=1)
  set(ARMIX_NETWORK_PRIVACY_HOSTS "" CACHE FILEPATH "Optional exact reviewed AdAway hosts data")
  if(ARMIX_NETWORK_PRIVACY_HOSTS)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    set(privacy_hosts_header "${CMAKE_CURRENT_BINARY_DIR}/browser_adaway_hosts.h")
    add_custom_command(OUTPUT "${privacy_hosts_header}"
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_network_privacy_hosts.py"
        "${ARMIX_NETWORK_PRIVACY_HOSTS}" "${privacy_hosts_header}"
      DEPENDS "${ARMIX_NETWORK_PRIVACY_HOSTS}" "${CMAKE_CURRENT_SOURCE_DIR}/generate_network_privacy_hosts.py"
      VERBATIM)
    target_sources(browser_workspace PRIVATE "${privacy_hosts_header}")
    target_include_directories(browser_workspace PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_compile_definitions(browser_workspace PRIVATE ARMIX_NETWORK_PRIVACY_ADAWAY=1)
  endif()
elseif(ARMIX_NETWORK_PRIVACY_HOSTS)
  message(FATAL_ERROR "AdAway data is restricted to network privacy qualification.")
endif()
option(ARMIX_NETWORK_PRIVACY_LOOPBACK_FIXTURE "Build separate non-distributable loopback test target" OFF)
if(ARMIX_NETWORK_PRIVACY_LOOPBACK_FIXTURE)
  if(NOT ARMIX_BROWSER_NETWORK_PRIVACY OR NOT ARMIX_NETWORK_PRIVACY_HOSTS)
    message(FATAL_ERROR "Loopback test target requires exact network privacy data and standard CEF.")
  endif()
  add_library(browser_network_privacy_fixture SHARED cef_workspace_win.cpp)
  SET_LIBRARY_TARGET_PROPERTIES(browser_network_privacy_fixture)
  set_target_properties(browser_network_privacy_fixture PROPERTIES OUTPUT_NAME ArSonBrowser
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/fixture")
  target_compile_features(browser_network_privacy_fixture PRIVATE cxx_std_20)
  target_compile_definitions(browser_network_privacy_fixture PRIVATE ARMIX_BROWSER_NETWORK_PRIVACY=1
    ARMIX_NETWORK_PRIVACY_ADAWAY=1 ARMIX_BROWSER_NETWORK_PRIVACY_LOOPBACK_FIXTURE=1)
  target_sources(browser_network_privacy_fixture PRIVATE "${privacy_hosts_header}")
  target_include_directories(browser_network_privacy_fixture PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
  target_link_libraries(browser_network_privacy_fixture PRIVATE cef_lib libcef_dll_wrapper ${CEF_STANDARD_LIBS})
  COPY_FILES(browser_network_privacy_fixture "${CEF_BINARY_FILES}" "${CEF_BINARY_DIR}" "$<TARGET_FILE_DIR:browser_network_privacy_fixture>")
  COPY_FILES(browser_network_privacy_fixture "${CEF_RESOURCE_FILES}" "${CEF_RESOURCE_DIR}" "$<TARGET_FILE_DIR:browser_network_privacy_fixture>")
  add_custom_command(TARGET browser_network_privacy_fixture POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${CEF_BINARY_DIR}/bootstrap.exe" "$<TARGET_FILE_DIR:browser_network_privacy_fixture>/ArSonBrowser.exe" VERBATIM)
endif()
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
if(ARMIX_BROWSER_NETWORK_PRIVACY)
  target_compile_definitions(browser_workspace_smoke PRIVATE ARMIX_BROWSER_NETWORK_PRIVACY=1)
endif()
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
