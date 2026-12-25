cmake_minimum_required(VERSION 3.22)
project(ARMixConsole VERSION 0.5.0 LANGUAGES C CXX)
# Owner FIELD and the explicitly admitted WebView Beta.4 profile; default OFF elsewhere.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_BENDER_CANDIDATE "Enable FLUX V3.4 in private FIELD" ON)
  if(NOT ARMIX_NATIVE_BENDER_CANDIDATE)
    message(FATAL_ERROR "FIELD requires FLUX native candidate; reconfigure with ARMIX_NATIVE_BENDER_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_BENDER_CANDIDATE "Opt-in private FLUX V3.4 native candidate; not public distribution" OFF)
endif()
option(ARMIX_NATIVE_ANTIVALS_CANDIDATE "Opt-in AntiVals M8 native owner audition; not public distribution" OFF)
# Dynamic EQ private FIELD candidate; never changes the public product profile.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE "Enable native Dynamic EQ in private FIELD" ON)
  if(NOT ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
    message(FATAL_ERROR "FIELD requires native Dynamic EQ")
  endif()
else()
  option(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE "Enable private native Dynamic EQ candidate" OFF)
endif()
# The authenticated FIELD lane is the explicit private audition opt-in.
# Fixed-inventory and public profiles have no FIELD_PREVIEW and stay unchanged.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_OPTIC_CANDIDATE "Enable OPTIC in private FIELD" ON)
  if(NOT ARMIX_NATIVE_OPTIC_CANDIDATE)
    message(FATAL_ERROR "FIELD requires OPTIC native candidate")
  endif()
else()
  option(ARMIX_NATIVE_OPTIC_CANDIDATE "Enable private OPTIC native FIELD audition" OFF)
endif()
if(ARMIX_NATIVE_OPTIC_CANDIDATE)
  add_compile_definitions(ARMIX_NATIVE_OPTIC_CANDIDATE=1)
endif()
# RappSon is an internal FIELD FX, not a bundled VST3. Keep public admission separate.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_RAPPSON_CANDIDATE "Enable RappSon Smart in integrated FIELD" ON)
  if(NOT ARMIX_NATIVE_RAPPSON_CANDIDATE)
    message(FATAL_ERROR "FIELD requires native RappSon; reconfigure with ARMIX_NATIVE_RAPPSON_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_RAPPSON_CANDIDATE "Enable private native RappSon candidate" OFF)
endif()
# FIELD_PREVIEW is exported by the trusted Windows portable build lane.
# Include the owner-accepted Limiter for attended field testing; ordinary
# and public builds retain their separate admission/guide requirement.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_LIMITER_CANDIDATE "Enable native Limiter in integrated FIELD" ON)
  if(NOT ARMIX_NATIVE_LIMITER_CANDIDATE)
    message(FATAL_ERROR "FIELD requires native Limiter; reconfigure with ARMIX_NATIVE_LIMITER_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_LIMITER_CANDIDATE "Enable isolated native Limiter candidate (not release-qualified)" OFF)
endif()
if(ARMIX_NATIVE_LIMITER_CANDIDATE)
  add_compile_definitions(ARMIX_NATIVE_LIMITER_CANDIDATE=1)
endif()
# Private FIELD listening candidate. Public admission requires owner
# acceptance and guide/artwork clearance, independently of Limiter.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_ENHANCER_CANDIDATE "Enable Enhancer in private FIELD" ON)
  if(NOT ARMIX_NATIVE_ENHANCER_CANDIDATE)
    message(FATAL_ERROR "FIELD requires Enhancer candidate; reconfigure with ARMIX_NATIVE_ENHANCER_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_ENHANCER_CANDIDATE "Enable unaccepted Enhancer candidate" OFF)
endif()
if(ARMIX_NATIVE_ENHANCER_CANDIDATE)
  add_compile_definitions(ARMIX_NATIVE_ENHANCER_CANDIDATE=1)
endif()
# KeyControl private FIELD candidate: real PCM and owned native editor.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_KEYCONTROL_CANDIDATE "Enable KeyControl in private FIELD" ON)
  if(NOT ARMIX_NATIVE_KEYCONTROL_CANDIDATE)
    message(FATAL_ERROR "FIELD requires KeyControl candidate; reconfigure with ARMIX_NATIVE_KEYCONTROL_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_KEYCONTROL_CANDIDATE "Enable KeyControl candidate" OFF)
endif()
if(ARMIX_NATIVE_KEYCONTROL_CANDIDATE)
  add_compile_definitions(ARMIX_NATIVE_KEYCONTROL_CANDIDATE=1)
endif()
# Harmony V2 is a private candidate until physical acceptance and public guide admission.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_HARMONY_V2_CANDIDATE "Enable Harmony V2 in private FIELD" ON)
  if(NOT ARMIX_NATIVE_HARMONY_V2_CANDIDATE)
    message(FATAL_ERROR "FIELD requires Harmony V2 candidate; reconfigure with ARMIX_NATIVE_HARMONY_V2_CANDIDATE=ON")
  endif()
else()
  option(ARMIX_NATIVE_HARMONY_V2_CANDIDATE "Enable unaccepted Harmony V2 candidate" OFF)
endif()
if(ARMIX_NATIVE_HARMONY_V2_CANDIDATE)
  add_compile_definitions(ARMIX_NATIVE_HARMONY_V2_CANDIDATE=1)
endif()
# ImmerSIB is owner-listening-approved and shipped in Windows public alpha.26.
# Official Windows releases explicitly enable this per-product flag; ordinary
# local/research builds default OFF, preserving approved SonKu P9.9 behavior.
option(ARMIX_IMMERSIB_RELEASE_CANDIDATE
       "Build the integrated ImmerSIB P9.9 audio + JUCE venue UI RC" OFF)
# Owner-approved 2026-11-22: P102.3 is the branded ImmerSIB profile.
# Retain historical option names for reproducible builds; ordinary SonKu
# still has no per-instance opt-in. The release flag selects both together.
option(ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH
       "ImmerSIB approved Fixed PA stage (historical flag name)" ${ARMIX_IMMERSIB_RELEASE_CANDIDATE})
if(ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH AND NOT ARMIX_IMMERSIB_RELEASE_CANDIDATE)
  message(FATAL_ERROR "ImmerSIB stage research requires branded candidate")
endif()
option(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH "ImmerSIB approved P102.3 musical EQ (historical flag name)" ${ARMIX_IMMERSIB_RELEASE_CANDIDATE})
if(ARMIX_IMMERSIB_RELEASE_CANDIDATE AND
   (NOT ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH OR NOT ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH))
  message(FATAL_ERROR "Branded ImmerSIB requires owner-approved P102.3 Fixed PA + Musical EQ; reconfigure both flags ON")
endif()
if(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH AND NOT ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH)
  message(FATAL_ERROR "Musical EQ requires Fixed PA research")
endif()
# Experimental P6 native profile: OFF by default in production/installer.
option(ARMIX_SONKU_EXPERIMENTAL_DIRECTIONAL_RT
       "Enable unqualified SonKu full KEMAR directional reflections on the native JUCE callback"
       OFF)
# Native XYZ/ACK v3: isolated research switch, OFF in every public installer.
# This implies the measured KEMAR full-elevation research tables explicitly
# and never changes the ordinary 46-byte SonKu v2 native FX ABI.
option(ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT
       "Enable P7.2 unqualified native real-time XYZ/v3 research adapter"
       OFF)
# P7.5 field-failure research: spatial MUSIC MID and strictly retain stereo SIDE.
# No effect on public builds or original P7.4 research unless explicit ON.
option(ARMIX_SONKU_EXPERIMENTAL_MUSIC_SAFE
       "Enable quarantined phase-preserving music-stereo P7.5 PCM only in XYZ research"
       OFF)
if(ARMIX_SONKU_EXPERIMENTAL_MUSIC_SAFE AND
   NOT ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT)
  message(FATAL_ERROR "P7.5 music-safe requires explicit native XYZ research ON")
endif()
# Research-only P8 acoustic diagnostic. Does NOT change public LIGHT,
# shipping presets, or P7.5 without explicit operator build flags.
option(ARMIX_SONKU_EXPERIMENTAL_P8_TRANSPARENT_BASS
       "Enable P8 original stereo low-frequency pressure with measured high-band HRTF"
       OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P8_TRANSPARENT_BASS AND
   NOT ARMIX_SONKU_EXPERIMENTAL_MUSIC_SAFE)
  message(FATAL_ERROR "P8 requires the isolated P7.5 music-safe research profile")
endif()
# P8.2 six-wall frequency-dependent material + shared LF/MID/HF late RT60.
# Separate from the P8.1 listening checkpoint and always OFF publicly.
option(ARMIX_SONKU_EXPERIMENTAL_P82_ROOM
       "Enable independently gated P8.2 six-surface 3-band research room"
       OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P82_ROOM AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P8_TRANSPARENT_BASS)
  message(FATAL_ERROR "P8.2 room requires P8.1 transparent-bass experiment")
endif()
# Isolated P8.3 physical speakers + music-LF A/B, public binaries OFF.
# Requires the already opt-in P8.2 native measured room/XYZ stack.
option(ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT
       "Enable P8.3 v4 native render mode and real-time speaker audition (unreleased)"
       OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P82_ROOM)
  message(FATAL_ERROR "P8.3 native speaker research requires P8.2 room ON")
endif()
# P8.4 v5, ONLY in private/research FAT binaries. Not a public default.
option(ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT
       "Enable P8.4 single-core music-fused native v5 research (headphone FAT only)"
       OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT)
  message(FATAL_ERROR "P8.4 research requires P8.3 typed native host as transport; old P8.3 modes remain hidden/rejected")
endif()
option(ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT
       "Enable opt-in P8.5 world-locked music scene for private headphone FAT" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT)
  message(FATAL_ERROR "P8.5 requires P8.4 native fusion research; production stays OFF")
endif()
# Isolated post-FAT P8.6 horizontal speaker focus. OFF in production.
option(ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT
       "Opt-in P8.6 horizontal speaker focus while keeping golden 0/3/4" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT)
  message(FATAL_ERROR "P8.6 focus requires P8.5 coherent-world research")
endif()
# P8.7 musical air and resonant FDN LF body, private A/B only.
option(ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT
       "Opt-in P8.7 music-first direct air + FDN LF body" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT)
  message(FATAL_ERROR "P8.7 music body requires P8.6 horizontal focus research")
endif()
# Listener-calibrated HRTF elevation independent of physical source XYZ.
option(ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT
       "Private P8.8 HRTF vertical alignment and source distance research" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT)
  message(FATAL_ERROR "P8.8 needs private P8.7 music-body research")
endif()
# P8.9 keeps old modes and original stereo, moves bounded far-field
# emphasis toward measured directional early reflections.
option(ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT
       "Private P8.9 headphone stereo/room coherence research" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT)
  message(FATAL_ERROR "P8.9 requires P8.8 perceptual alignment")
endif()
# P9.0 opt-in experiment. Production builds and previous P8.x modes remain OFF.
option(ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT
       "Private P9 true external speaker two-source binaural PCM experiment" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT)
  message(FATAL_ERROR "P9.0 requires P8.9 research branch baseline")
endif()
# Private P9.4 perceptual A/B: default OFF and never silently changes P9.1.
option(ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH
       "Private front/back HRTF/early reflection depth calibration experiment" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT)
  message(FATAL_ERROR "P9.4 depth cue requires the P9 measured two-speaker engine")
endif()
# Optional P9.5 upward-only, slow electrical musical presence. No public default.
option(ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE
       "Private P9.5 cinema/venue music-level compensation" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT)
  message(FATAL_ERROR "P9.5 requires P9 measured spatial engine")
endif()
# Private stage-speaker reinforcement, isolated from P9.5 production.
option(ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT
       "Private P9.6 stage-speaker LF/HF distance retention over 2m" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE)
  message(FATAL_ERROR "P9.6 requires P9.5 musical presence and P9 world speaker")
endif()
# P9.7 is research only and never changes the approved P9.6 checkpoint.
option(ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT
       "Private P9.7 concert bass impact, center HRTF and binaural early air" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT)
  message(FATAL_ERROR "P9.7 requires the P9.6 sound-reinforced world-speaker engine")
endif()
# Typed native v12 voicing of Signature/Cinema/Studio: P9.7 Venue remains immutable.
option(ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING
       "Private P9.8 scene bass/voice/air voicing; preserve approved P9.7 Venue" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT)
  message(FATAL_ERROR "P9.8 requires P9.7 approved stage; public default OFF")
endif()
# P9.9 adds modest adaptive center-vocal articulation and spatial unmasking.
# Named scenes only; P9.8 is an independent immutable reference on its branch.
option(ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH
       "Private low-cost musical vocal focus; keep P9.8/approved Venue unchanged" OFF)
if(ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH AND
   NOT ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING)
  message(FATAL_ERROR "P9.9 requires P9.8 native typed scene voicings")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# P0 Windows 10 fresh-install portability: the compiler's default /MD
# silently requires a machine-wide Microsoft VC++ Redistributable which is
# present on CI runners but NOT guaranteed on end-user Windows 10 PCs.
# Choose one matching static CRT across BOTH JUCE static libraries and the
# native mixer, before JUCE targets are created. Explicit downstream
# toolchain selection remains respected. Does NOT replace WebView2 Runtime.
if (MSVC AND WIN32 AND NOT DEFINED CMAKE_MSVC_RUNTIME_LIBRARY)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

# Compiled qualification surface, never opened by default.
option(ARMIX_NATIVE_MIXER_PILOT "Compile native mixer qualification surface" ON)
option(ARMIX_NATIVE_MIXER_PRIMARY "Launch native mixer as primary surface in dedicated development FIELD" OFF)
if(ARMIX_NATIVE_MIXER_PRIMARY AND NOT ARMIX_NATIVE_MIXER_PILOT)
  message(FATAL_ERROR "Native primary requires native mixer components")
endif()
# An explicit engineering profile, not a change to public WebView packaging.
option(ARMIX_NATIVE_WEBVIEW_FREE "Exclude legacy WebView code and UI resources from the native FIELD executable" OFF)
set(ARMIX_RELEASE_TAG "" CACHE STRING "Verified official release tag")
include(cmake/NativeWindowsPublicProfile.cmake)
option(ARMIX_NATIVE_WINDOWS_RC "Compile the non-publishing Windows Native release candidate" OFF)
if(ARMIX_NATIVE_WEBVIEW_FREE AND (NOT ARMIX_NATIVE_MIXER_PRIMARY OR ARMIX_M9_BETA_QUALIFICATION OR
                                  ARMIX_M9_PRIVATE_RC OR
                                  (ARMIX_RELEASE_TAG AND NOT ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG)))
  message(FATAL_ERROR "Browser-free profile requires the dedicated native mixer and cannot qualify a public WebView build")
endif()
# FIELD always enables Multiband and Dynamic EQ. Reject an incompatible
# mixer profile before any JUCE or asset preparation (not at the FX gate).
if("$ENV{FIELD_PREVIEW}" STREQUAL "true" AND ARMIX_NATIVE_MIXER_PILOT
   AND NOT ARMIX_NATIVE_WEBVIEW_FREE)
  message(FATAL_ERROR
    "Native SVG FIELD requires ARMIX_NATIVE_MIXER_PRIMARY=ON and ARMIX_NATIVE_WEBVIEW_FREE=ON. "
    "Use the dedicated native mixer FIELD lane; the generic WebView FIELD lane is not the SVG build.")
endif()
set(ARMIX_HAS_WEB_BROWSER 1)
set(ARMIX_NEEDS_WEBVIEW2 ${WIN32})
if(ARMIX_NATIVE_WEBVIEW_FREE)
  set(ARMIX_HAS_WEB_BROWSER 0)
  set(ARMIX_NEEDS_WEBVIEW2 FALSE)
endif()
if (NOT DEFINED JUCE_ROOT)
  message(FATAL_ERROR "Pass -DJUCE_ROOT=C:/path/to/JUCE (8.0.15+ required)")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
# JUCE 8.0.15 WaveShell class indices move after setHostContext.
# Apply audited upstream 3fa28d0 ordering correction before compilation.
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_juce_vst3_waveshell.py"
            --juce-root "${JUCE_ROOT}"
    RESULT_VARIABLE ARMIX_WAVESHELL_PATCH_RESULT
    OUTPUT_VARIABLE ARMIX_WAVESHELL_PATCH_MESSAGE
    ERROR_VARIABLE ARMIX_WAVESHELL_PATCH_ERROR)
if(NOT ARMIX_WAVESHELL_PATCH_RESULT EQUAL 0)
  message(FATAL_ERROR "JUCE WaveShell VST3 host fix not verified: ${ARMIX_WAVESHELL_PATCH_ERROR}")
endif()
message(STATUS "${ARMIX_WAVESHELL_PATCH_MESSAGE}")
if(WIN32 AND ARMIX_HAS_WEB_BROWSER)
  execute_process(
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_juce_webview_mixer_zoom.py"
              --juce-root "${JUCE_ROOT}"
      RESULT_VARIABLE ARMIX_MIXER_ZOOM_PATCH_RESULT
      OUTPUT_VARIABLE ARMIX_MIXER_ZOOM_PATCH_MESSAGE
      ERROR_VARIABLE ARMIX_MIXER_ZOOM_PATCH_ERROR)
  if(NOT ARMIX_MIXER_ZOOM_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "JUCE WebView2 mixer zoom bridge not verified: ${ARMIX_MIXER_ZOOM_PATCH_ERROR}")
  endif()
  message(STATUS "${ARMIX_MIXER_ZOOM_PATCH_MESSAGE}")
endif()
if(WIN32)
  execute_process(
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_juce_wasapi_endpoint_scan.py"
              --juce-root "${JUCE_ROOT}"
      RESULT_VARIABLE ARMIX_WASAPI_SCAN_PATCH_RESULT
      OUTPUT_VARIABLE ARMIX_WASAPI_SCAN_PATCH_MESSAGE
      ERROR_VARIABLE ARMIX_WASAPI_SCAN_PATCH_ERROR)
  if(NOT ARMIX_WASAPI_SCAN_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "JUCE WASAPI endpoint lifetime fix not verified: ${ARMIX_WASAPI_SCAN_PATCH_ERROR}")
  endif()
  message(STATUS "${ARMIX_WASAPI_SCAN_PATCH_MESSAGE}")
  execute_process(
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/patch_juce_directsound_buffer_restore.py"
              --juce-root "${JUCE_ROOT}"
      RESULT_VARIABLE ARMIX_DIRECTSOUND_RESTORE_PATCH_RESULT
      OUTPUT_VARIABLE ARMIX_DIRECTSOUND_RESTORE_PATCH_MESSAGE
      ERROR_VARIABLE ARMIX_DIRECTSOUND_RESTORE_PATCH_ERROR)
  if(NOT ARMIX_DIRECTSOUND_RESTORE_PATCH_RESULT EQUAL 0)
    message(FATAL_ERROR "JUCE DirectSound bounded restore fix not verified: ${ARMIX_DIRECTSOUND_RESTORE_PATCH_ERROR}")
  endif()
  message(STATUS "${ARMIX_DIRECTSOUND_RESTORE_PATCH_MESSAGE}")
endif()
add_subdirectory("${JUCE_ROOT}" "${CMAKE_BINARY_DIR}/juce")
# The independent exact-byte verifier must use the SAME Python interpreter
# selected by CMake to generate compressed favicon/PNG resources (Windows
# runners can have several Python versions with different zlib builds).
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/approved-gui-python.txt" "${Python3_EXECUTABLE}\n")
set(ARMIX_BRAND_DIR "${CMAKE_CURRENT_BINARY_DIR}/brand_icons")
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate_brand_icons.py"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/assets/icon/brand-master-1024.png"
            --out "${ARMIX_BRAND_DIR}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RESULT_VARIABLE ARMIX_BRAND_STATUS)
if (NOT ARMIX_BRAND_STATUS EQUAL 0)
    message(FATAL_ERROR "ArSonMix branding resource generation failed")
endif()

# Original ArSonVerb v1.0.1 AGPL C++ DSP only: NO second JUCE/VST runtime,
# network fetch, extra audio callback or duplicate mixer graph.
add_library(ARMixArVerbCore STATIC
    third_party/arsonverb/src/Reverb.cpp
    third_party/arsonverb/src/Presets.cpp
    third_party/arsonverb/src/arverb_c.cpp)
target_include_directories(ARMixArVerbCore PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/arsonverb/include")
target_compile_features(ARMixArVerbCore PUBLIC cxx_std_17)
# Match the upstream C ABI version contract; NEVER use ArSonMix project version.
target_compile_definitions(ARMixArVerbCore PRIVATE ARVERB_BUILD_VERSION="1.0.1")

# Genuine Inter UI typeface: one byte-for-byte checked-in SIL OFL-licensed
# static Inter-Regular.ttf subset (Bluesky Social source, documented below). Generated as a UNIQUE JUCE resource namespace:
# native application never relies on users installing a Windows font, and
# neither test nor installer fetches a font at build or runtime.
include(cmake/EmbeddedInter.cmake)
armix_embed_inter("${CMAKE_CURRENT_SOURCE_DIR}")

# Standalone, explicit-only p50/p95/p99 CPU profile across ASIO-like blocks.
# Synthetic/offline results are informational, NEVER a device FAT gate.
add_executable(ARMixVocalReverbCpuProfile EXCLUDE_FROM_ALL
    tools/native_vocal_reverb_cpu_profile.cpp)
target_link_libraries(ARMixVocalReverbCpuProfile PRIVATE ARMixArVerbCore)
target_compile_features(ARMixVocalReverbCpuProfile PRIVATE cxx_std_17)


option(ARMIX_BROWSER_WORKSPACE "Enable integrated isolated Browser in a qualified CEF FIELD" OFF)
if(ARMIX_BROWSER_WORKSPACE AND NOT WIN32)
  message(FATAL_ERROR "Browser workspace requires Windows CEF runtime")
endif()
juce_add_gui_app(ARMixConsole
    PRODUCT_NAME "AR MIX Studio"
    ICON_BIG "${ARMIX_BRAND_DIR}/arsonmix-256.png"
    ICON_SMALL "${ARMIX_BRAND_DIR}/arsonmix-32.png"
    COMPANY_NAME "AR MIX Open Source"
    BUNDLE_ID "org.armix.studio"
    # macOS TCC: CoreAudio input must display a valid user-facing privacy prompt.
    # This is a FREE Info.plist attribute, not a paid Apple signing entitlement.
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Allow ArSonMix to receive audio from microphone and connected audio interfaces."
    NEEDS_WEB_BROWSER ${ARMIX_HAS_WEB_BROWSER}
    NEEDS_WEBVIEW2 ${ARMIX_NEEDS_WEBVIEW2}
    NEEDS_CURL FALSE)

# The approved operator GUI is generated from the EXACT Pages sources at
# configure time. Never compile legacy web/index.html or console-native.html.
# User-approved /preview/ iframe uses preview-v2 DOM + PNG-button variant.
if(ARMIX_HAS_WEB_BROWSER)
set(ARMIX_APPROVED_GUI_DIR "${CMAKE_CURRENT_BINARY_DIR}/approved_gui")
file(GLOB_RECURSE ARMIX_APPROVED_GUI_SOURCE_INPUTS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/site/preview-v2/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/site/preview-buttons/assets/*"
    "${CMAKE_CURRENT_SOURCE_DIR}/design-references/enhancer/*")
list(APPEND ARMIX_APPROVED_GUI_SOURCE_INPUTS
    "${CMAKE_CURRENT_SOURCE_DIR}/web/approved-native-bridge.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/mixer-native-limiter.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/approved-floating-fx-bridge.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/approved-native-context-menu.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/approved-native-legal.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/anti-noiz/web/editor.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/anti-noiz/web/editor.css"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/anti-noiz/web/native_transport.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/anti-noiz/web/native_entry.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/key-control/web/ArSonMix_KeyControl_V6.html"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/stage_keycontrol_native.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/key-control/web/native-frame.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/tools/key-control/web/native-host.js"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/stage_enhancer_native.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_approved_native_gui.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_pages.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/compose_native_peq.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/compose_idle_mixer.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/compose_clean_ribbon.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/clean_ribbon_v6.css"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/startup/aurora-wordmark-chromium.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${ARMIX_APPROVED_GUI_SOURCE_INPUTS})
execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_approved_native_gui.py"
            --out "${ARMIX_APPROVED_GUI_DIR}"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RESULT_VARIABLE ARMIX_GUI_BUNDLE_STATUS
    OUTPUT_VARIABLE ARMIX_GUI_BUNDLE_LOG
    ERROR_VARIABLE ARMIX_GUI_BUNDLE_ERROR)
if (NOT ARMIX_GUI_BUNDLE_STATUS EQUAL 0)
    message(FATAL_ERROR "Approved Pages GUI native bundle failed: ${ARMIX_GUI_BUNDLE_ERROR}")
endif()
message(STATUS "${ARMIX_GUI_BUNDLE_LOG}")
file(GLOB_RECURSE ARMIX_APPROVED_GUI_BINARIES CONFIGURE_DEPENDS
    "${ARMIX_APPROVED_GUI_DIR}/assets/*")
list(SORT ARMIX_APPROVED_GUI_BINARIES)
set(ARMIX_WEB_UI_RESOURCES
    "${ARMIX_APPROVED_GUI_DIR}/index.html"
    "${ARMIX_APPROVED_GUI_DIR}/fx-window.html"
    "${ARMIX_APPROVED_GUI_DIR}/player-window.html" ${ARMIX_APPROVED_GUI_BINARIES})
else()
    set(ARMIX_NATIVE_MENU_ARTWORK "${CMAKE_CURRENT_SOURCE_DIR}/assets/startup/aurora-wordmark-chromium.png")
endif()
# Generate only the active, independent Guitar FX hardware layers before
# globs are evaluated. Never embed deprecated prototype pictures or pictures
# of non-playable modules (no chorus/reverb/etc in this native rig).
# All ON/OFF layers use identical geometry and are drawn inside fixed bounds.
find_program(ARMIX_GUITAR_NODE_EXECUTABLE NAMES node REQUIRED)
execute_process(
    COMMAND "${ARMIX_GUITAR_NODE_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/build_guitar_fx_layered_assets.mjs"
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    RESULT_VARIABLE ARMIX_GUITAR_ART_RESULT
    OUTPUT_VARIABLE ARMIX_GUITAR_ART_LOG
    ERROR_VARIABLE ARMIX_GUITAR_ART_ERROR)
if(NOT ARMIX_GUITAR_ART_RESULT EQUAL 0)
    message(FATAL_ERROR "Guitar FX layer generation failed: ${ARMIX_GUITAR_ART_ERROR}")
endif()
message(STATUS "${ARMIX_GUITAR_ART_LOG}")
# Optional hi-resolution artist layers are copied on top of the deterministic
# fallback *at configure time*, never loaded at runtime from user paths.
# Art approval adds the 12 PNGs to artist-source/; the source/audio contract
# remains unchanged. The shipped binary contains embedded PNG bytes only.
set(ARMIX_GUITAR_ART_SOURCE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/design-references/guitar-fx/artist-source"
    CACHE PATH "Optional approved photo-real Guitar FX artist PNG source")
if(IS_DIRECTORY "${ARMIX_GUITAR_ART_SOURCE_DIR}")
    # Reject incomplete/misaligned artist exports before CMake embeds them.
    # A changed ON/OFF silhouette or outer frame would cause visible flicker.
    execute_process(
        COMMAND "${ARMIX_GUITAR_NODE_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/scripts/validate_guitar_fx_artist_source.mjs"
            "${ARMIX_GUITAR_ART_SOURCE_DIR}"
        RESULT_VARIABLE ARMIX_GUITAR_ART_CHECK_RESULT
        OUTPUT_VARIABLE ARMIX_GUITAR_ART_CHECK_LOG
        ERROR_VARIABLE ARMIX_GUITAR_ART_CHECK_ERROR)
    if(NOT ARMIX_GUITAR_ART_CHECK_RESULT EQUAL 0)
        message(FATAL_ERROR
            "Invalid Guitar FX artist layers: ${ARMIX_GUITAR_ART_CHECK_ERROR}")
    endif()
    message(STATUS "${ARMIX_GUITAR_ART_CHECK_LOG}")
    foreach(ARMIX_GFX_ASSET
        gfx-amp-head.png gfx-cabinet.png gfx-pedal-gate-body.png
        gfx-pedal-drive-body.png gfx-knob.png gfx-switch-off.png
        gfx-switch-on.png gfx-button-off.png gfx-button-on.png
        gfx-panel.png gfx-stomp-off.png gfx-stomp-on.png)
        if(NOT EXISTS "${ARMIX_GUITAR_ART_SOURCE_DIR}/${ARMIX_GFX_ASSET}")
            message(FATAL_ERROR "Incomplete approved Guitar FX art source: ${ARMIX_GFX_ASSET}")
        endif()
        configure_file(
            "${ARMIX_GUITAR_ART_SOURCE_DIR}/${ARMIX_GFX_ASSET}"
            "${CMAKE_CURRENT_SOURCE_DIR}/design-references/guitar-fx/assets/${ARMIX_GFX_ASSET}"
            COPYONLY)
    endforeach()
    message(STATUS "Guitar FX approved layered artist art selected")
else()
    message(STATUS "Guitar FX deterministic layered fallback selected")
endif()
file(GLOB ARMIX_GUITAR_SKIN_PNGS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/design-references/guitar-fx/assets/gfx-*.png")
list(SORT ARMIX_GUITAR_SKIN_PNGS)
set(ARMIX_IMERSIB_SCENE_PNG_SOURCES)
if(ARMIX_IMMERSIB_RELEASE_CANDIDATE)
  foreach(name IN ITEMS scene_live_concert scene_royal_concert_hall
      scene_arena_thunder scene_front_row_power scene_symphonic_palace
      scene_velvet_cinema)
    set(scene "${CMAKE_CURRENT_SOURCE_DIR}/assets/imersip/scenes/${name}.png")
    if(NOT EXISTS "${scene}")
      message(FATAL_ERROR "Missing ImmerSIB venue image: ${scene}")
    endif()
    list(APPEND ARMIX_IMERSIB_SCENE_PNG_SOURCES "${scene}")
  endforeach()
endif()
# Every original and third-party notice is compiled into the same native JUCE
# executable. No adjacent legal .txt/.md files in any installed/portable tree.
# Keep these resource basenames stable, alphanumeric names: EmbeddedLegalResources.h maps them.
set(ARMIX_LEGAL_EMBED_DIR "${CMAKE_CURRENT_BINARY_DIR}/approved_legal")
file(MAKE_DIRECTORY "${ARMIX_LEGAL_EMBED_DIR}")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
               "${ARMIX_LEGAL_EMBED_DIR}/armixagpl.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE-NOTICE.txt"
               "${ARMIX_LEGAL_EMBED_DIR}/armixnotice.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/docs/THIRD_PARTY_8D_SONKU_HRTF.md"
               "${ARMIX_LEGAL_EMBED_DIR}/armixhrirmit.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith/LICENSE-STRETCH.txt"
               "${ARMIX_LEGAL_EMBED_DIR}/armixsignalsmithstretch.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith/LICENSE-LINEAR.txt"
               "${ARMIX_LEGAL_EMBED_DIR}/armixsignalsmithlinear.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/web/assets/fonts/OFL-LICENSE-Inter.txt"
               "${ARMIX_LEGAL_EMBED_DIR}/armixinterofl.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/installer/VB-CABLE-NOTICE.txt"
               "${ARMIX_LEGAL_EMBED_DIR}/armixvbcablenotice.txt" COPYONLY)
# Explicit allowlist avoids picking up stale resources from an earlier
# incremental configure and keeps BinaryData contents reproducible.
set(ARMIX_LEGAL_RESOURCE_FILES
    "${ARMIX_LEGAL_EMBED_DIR}/armixagpl.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixnotice.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixhrirmit.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixsignalsmithstretch.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixsignalsmithlinear.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixinterofl.txt"
    "${ARMIX_LEGAL_EMBED_DIR}/armixvbcablenotice.txt")
list(LENGTH ARMIX_LEGAL_RESOURCE_FILES ARMIX_LEGAL_RESOURCE_COUNT)
if(NOT ARMIX_LEGAL_RESOURCE_COUNT EQUAL 7)
  message(FATAL_ERROR "All seven exact-source legal documents must be embedded")
endif()
foreach(ARMIX_LEGAL_RESOURCE IN LISTS ARMIX_LEGAL_RESOURCE_FILES)
  if(NOT EXISTS "${ARMIX_LEGAL_RESOURCE}")
    message(FATAL_ERROR "Missing legal BinaryData source: ${ARMIX_LEGAL_RESOURCE}")
  endif()
endforeach()
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/HarmonyArtwork.cmake")
# Native SonKu visual pilot: always compile on this development branch, but
# expose its live editor only with the explicit runtime environment opt-in.
option(ARMIX_SONKU_NATIVE_GUI_PILOT "Compile native SonKu SVG/PNG editor pilot" OFF)
if(ARMIX_SONKU_NATIVE_GUI_PILOT)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_SONKU_NATIVE_GUI_PILOT=1)
  set(ARMIX_SONKU_NATIVE_ARTWORK
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_pan_slider.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_brushed_graphite.jpg"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_fastener.svg"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_listener_preview.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_room_3d.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_speaker_approved.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_thumb.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_knob_reference.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_button_skin.svg"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_knob_gold_clean.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_button_skin_clean.svg"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/sonku_v12_knob.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/graphite.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/room.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/rotary.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/Inter-SemiBold.otf"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/Inter-Italic.otf"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/transport_idle.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/transport_hover.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/transport_pressed.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/transport_selected.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/transport_disabled.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/compact_idle.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/compact_hover.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/compact_pressed.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/compact_selected.png"
      "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/photo-v6/compact_disabled.png")
endif()
juce_add_binary_data(ARMixAssets SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-chassis.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-close.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-engraved-title.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-lcd-glass.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-mix-rotor.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-series-label.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-throw-chrome.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-throw-lettering-lit.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-throw-lettering.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-throw-plunger.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/vocal-throw-afterglow/vt6-throw-ring-lit.png"
    ${ARMIX_SONKU_NATIVE_ARTWORK}
    ${ARMIX_WEB_UI_RESOURCES}
    ${ARMIX_NATIVE_MENU_ARTWORK}
    ${ARMIX_GUITAR_SKIN_PNGS}
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/graphic-eq31/slider_eq_grp.svg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/graphic-eq31/geq31_knob_black.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/graphic-eq31/geq31_brushed_metal.jpg"
    ${ARMIX_LEGAL_RESOURCE_FILES}
    "${ARMIX_BRAND_DIR}/arsonmix-256.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/site/media/console-overview-960.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/startup/arsonmix-splash-background.jpg"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/startup/aurora-v3-chassis.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/startup/aurora-fader-silver.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/web/assets/faders/FADER-ARI-SILVER.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/dlms-v71-brushed.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/dlms-v76-ari-cast-2x.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/dlms-v72-speaker-skeleton.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-steel-cap.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-close.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-25-idle.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-25-active.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-21-idle.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-21-active.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-19-idle.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-19-active.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-22-idle.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/lms/afs-v3-key-22-active.png"
    ${ARMIX_IMERSIB_SCENE_PNG_SOURCES}
    "${ARMIX_HARMONY_CHASSIS_RESOURCE}"
    "${ARMIX_HARMONY_FOREGROUND_RESOURCE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/harmony-v2/hv2_knob_pitch.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/harmony-v2/hv2_knob_small.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/harmony-v2/hv4_machined_cap.png")
if(ARMIX_NATIVE_BENDER_CANDIDATE)
  include(cmake/BenderArtwork.cmake)
  armix_enable_native_bender(ARMixConsole)
endif()
if(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
  include(cmake/AntiValsNative.cmake)
  armix_enable_native_antivals(ARMixConsole)
endif()
if(ARMIX_HAS_WEB_BROWSER)
  target_include_directories(ARMixConsole PRIVATE "${ARMIX_APPROVED_GUI_DIR}")
endif()
if(ARMIX_NATIVE_WEBVIEW_FREE)
  include(cmake/NativeAntiNoizArtwork.cmake)
  include(cmake/NativeLegacyHarmonyArtwork.cmake)
  armix_enable_native_legacy_harmony_editor("${CMAKE_CURRENT_SOURCE_DIR}")
  armix_enable_native_anti_noiz_editor("${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(ARMixConsole PRIVATE NativeAntiNoizAssets NativeLegacyHarmonyAssets)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_ANTI_NOIZ_EDITOR=1 ARMIX_NATIVE_LEGACY_HARMONY_EDITOR=1)
endif()
if(ARMIX_NATIVE_WEBVIEW_FREE AND ARMIX_NATIVE_KEYCONTROL_CANDIDATE)
  include(cmake/NativeKeyControlArtwork.cmake)
  armix_enable_native_key_control_editor("${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(ARMixConsole PRIVATE NativeKeyControlAssets)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_KEYCONTROL_EDITOR=1)
endif()
if(ARMIX_NATIVE_WEBVIEW_FREE AND ARMIX_NATIVE_LIMITER_CANDIDATE)
  include(cmake/NativeLimiterArtwork.cmake)
  armix_enable_native_limiter_editor("${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(ARMixConsole PRIVATE NativeLimiterAssets)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_LIMITER_EDITOR=1)
endif()
if(ARMIX_NATIVE_WEBVIEW_FREE AND ARMIX_NATIVE_ENHANCER_CANDIDATE)
  include(cmake/NativeEnhancerArtwork.cmake)
  armix_enable_native_enhancer_editor("${CMAKE_CURRENT_SOURCE_DIR}")
  target_link_libraries(ARMixConsole PRIVATE NativeEnhancerAssets)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_ENHANCER_EDITOR=1)
endif()
if(ARMIX_NATIVE_MIXER_PILOT)
  include(cmake/NativeMixerArtwork.cmake)
  armix_stage_native_mixer_artwork("${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/native-mixer-artwork")
  target_link_libraries(ARMixConsole PRIVATE NativeMixerArtwork)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_MIXER_PILOT=1)
  if(ARMIX_NATIVE_MIXER_PRIMARY)
    target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_MIXER_PRIMARY=1)
    target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_TITANIUM_COMP=1)
    target_sources(ARMixConsole PRIVATE src/NativeTitaniumCompressorEditor.cpp)
    juce_add_binary_data(ARMixTitaniumCompArtwork HEADER_NAME NativeTitaniumCompressorAssets.h
      NAMESPACE NativeTitaniumCompressorAssets SOURCES
      assets/fx/titanium-compressor/compressor_knob.png
      assets/fx/titanium-compressor/compressor_brushed.jpg
      assets/fx/titanium-compressor/compressor_power.svg)
    target_link_libraries(ARMixConsole PRIVATE ARMixTitaniumCompArtwork)
    target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_TITANIUM_EQ=1)
    target_sources(ARMixConsole PRIVATE src/NativeTitaniumEqEditor.cpp)
    juce_add_binary_data(ARMixTitaniumEqArtwork HEADER_NAME NativeTitaniumEqAssets.h
      NAMESPACE NativeTitaniumEqAssets SOURCES
      assets/fx/titanium-eq/eq_knob.png
      assets/fx/titanium-eq/eq_brushed.jpg
      assets/fx/titanium-eq/eq_power.svg)
    target_link_libraries(ARMixConsole PRIVATE ARMixTitaniumEqArtwork)
  endif()
endif()
# Only the production GUI embeds the owner's complete grouped EQ31 SVG; isolated native
# FX tests use the procedural fallback without depending on BinaryData.
if(ARMIX_BROWSER_WORKSPACE)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_BROWSER_WORKSPACE=1)
endif()
target_compile_definitions(ARMixConsole PRIVATE ARMIX_GEQ31_VECTOR_ASSET=1 ARMIX_HARMONY_V2_NATIVE_EDITOR=1)

target_link_libraries(ARMixConsole PRIVATE ARMixArVerbCore)
target_link_libraries(ARMixConsole PRIVATE ARMixReverbInterFont)
# Audio Editor V3: approved original Lucide SVGs, one app-only resource namespace.
file(GLOB ARMIX_AUDIO_EDITOR_ICONS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/design/audio-editor/v3/icons/*.svg")
juce_add_binary_data(ARMixAudioEditorArtwork HEADER_NAME AudioEditorArtworkData.h NAMESPACE AudioEditorArtworkData SOURCES ${ARMIX_AUDIO_EDITOR_ICONS})
target_link_libraries(ARMixConsole PRIVATE ARMixAudioEditorArtwork)
if(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
  file(GLOB DYNAMIC_EQ_ASSETS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/engine/builtin_fx/dynamic_eq/assets/*.svg" "${CMAKE_CURRENT_SOURCE_DIR}/engine/builtin_fx/dynamic_eq/assets/*.png")
  juce_add_binary_data(ARMixDynamicEqArtwork HEADER_NAME DynamicEqArtworkData.h NAMESPACE DynamicEqArtworkData SOURCES ${DYNAMIC_EQ_ASSETS})
  target_link_libraries(ARMixConsole PRIVATE ARMixDynamicEqArtwork)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE=1)
endif()
if(ARMIX_NATIVE_RAPPSON_CANDIDATE OR ARMIX_NATIVE_OPTIC_CANDIDATE)
  # Both editors use the same existing checked-in OFL face; OPTIC must not
  # require enabling the unrelated RappSon processor to get its font.
  juce_add_binary_data(ARMixRappSonDoto NAMESPACE RappSonFonts HEADER_NAME RappSonFonts.h
      SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/assets/fx/sonku-native/flagship-v2/Doto.ttf")
  target_link_libraries(ARMixConsole PRIVATE ARMixRappSonDoto)
endif()
if(ARMIX_NATIVE_RAPPSON_CANDIDATE)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_RAPPSON_SHARED_INTER=1)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_RAPPSON_CANDIDATE=1 RAPPSON_EMBED_DIGITAL_FONT=1)
endif()
# The trusted portable FIELD lane must include the private Multiband candidate.
if("$ENV{FIELD_PREVIEW}" STREQUAL "true")
  option(ARMIX_NATIVE_MULTIBAND_CANDIDATE "Enable Multiband V4.1 in private FIELD" ON)
  if(NOT ARMIX_NATIVE_MULTIBAND_CANDIDATE)
    message(FATAL_ERROR "FIELD requires Multiband V4.1 native candidate")
  endif()
else()
  option(ARMIX_NATIVE_MULTIBAND_CANDIDATE "Enable isolated native Multiband V4.1 WebView candidate" OFF)
endif()
if(ARMIX_NATIVE_MULTIBAND_CANDIDATE)
  include(cmake/MultibandV41Assets.cmake)
  armix_enable_multiband_v41_assets(ARMixConsole)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_MULTIBAND_CANDIDATE=1)

endif()
if(ARMIX_NATIVE_OPTIC_CANDIDATE)
  include(cmake/OpticV22Assets.cmake)
  armix_enable_optic_v22_assets(ARMixConsole)
endif()
target_compile_definitions(ARMixConsole PRIVATE ARMIX_REVERB_INTER_EMBEDDED=1)
target_sources(ARMixConsole PRIVATE src/Main.cpp src/LiveAudioEngine.h engine/builtin_fx/HarmonyDsp.h engine/builtin_fx/HarmonyMusicKey.h engine/builtin_fx/ChannelHarmonyProcessor.h engine/builtin_fx/SonKuSpatialProcessor.h engine/builtin_fx/sonku/SonKuSpatialCore.h engine/builtin_fx/sonku/SonKuMeasuredHrir.h src/VstOrbitController.h engine/core/MixerRoutingPlan.h engine/core/ChannelRoutingContract.h engine/core/ChannelSendPlan.h engine/core/AuxBusPlan.h engine/core/PreparedMixerBlock.h engine/core/MasterOutputMonoPolicy.h engine/core/LiveChannelFxGraph.h engine/core/PreparedNativeMixerSession.h engine/core/NativeDryRouteCommand.h engine/core/RealtimeRoutePublisher.h engine/device/LiveInputPortRegistry.h src/LiveDryRoutingLab.h engine/core/OrbitPhase.h engine/core/OrbitControlPolicy.h engine/core/OrbitMotion.h engine/core/OrbitDistanceMapping.h engine/core/DearVrPolarPolicy.h src/PluginCatalog.h src/NativeFxParameterHotkey.h src/NativeHotkeyCommandPlan.h src/FactoryFxRegistry.h src/PluginVault.h src/PortableWorkspace.h src/StudioBackup.h src/DiagnosticsRecorder.h src/StereoPan.h src/NativePresetArchive.h src/NativeShowSchema.h src/NativeDryShowRecall.h src/VstBusLayout.h src/LiveGraphHandoff.h src/DiagnosticTone.h engine/core/RealtimeHealthHistogram.h engine/core/CallbackCadenceEvidence.h engine/diagnostics/CrackleEvidenceWindow.h engine/device/AdaptiveClockBridge.h engine/device/AudioProfilePolicy.h engine/device/PeriodCapabilityEvidence.h engine/device/SessionLifecycle.h engine/device/WasapiCapabilityProbe.h engine/device/JuceIndependentClockDevice.h engine/device/LiveSecondaryOutputDevice.h engine/device/LiveSecondaryCaptureDevice.h engine/device/SecondaryCaptureClockStream.h engine/core/LiveOutputRouteGate.h engine/device/ClockBridgeSizing.h engine/device/IndependentStreamFormatFence.h engine/device/DirectRestoreBackoff.h engine/device/IndependentStreamWatchdog.h engine/device/BridgeContinuityGate.h engine/device/EndpointIdentityPolicy.h engine/device/WasapiEndpointIdentityGuard.h engine/device/AsioStartupPolicy.h engine/device/AsioPriorityDeviceManager.h engine/device/JuceActivePortSnapshot.h engine/device/AsioRegistrationPolicy.h engine/device/AsioRegistryIdentityProbe.h engine/device/DirectRouteFence.h)
# Explicit UTF-8 source decoding: native channel icons are Unicode, and
# MSVC's machine-specific ANSI source charset corrupts emoji literals.
# Limit the flag to C++ (not Windows .rc/resource compilation).
if(MSVC)
  target_compile_options(ARMixConsole PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
endif()
# Stamp the build source in Copy Audio Report, including Windows field trials.
execute_process(COMMAND git rev-parse --verify HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE ARMIX_BUILD_SOURCE_SHA OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE ARMIX_BUILD_SOURCE_STATUS ERROR_QUIET)
if(NOT ARMIX_BUILD_SOURCE_STATUS EQUAL 0 OR NOT ARMIX_BUILD_SOURCE_SHA MATCHES "^[0-9a-f]+$")
  set(ARMIX_BUILD_SOURCE_SHA "unavailable")
endif()
if(ARMIX_NATIVE_MULTIBAND_CANDIDATE)
  if(WIN32 AND "$ENV{FIELD_PREVIEW}" STREQUAL "true")
    target_compile_definitions(ARMixConsole PRIVATE ARMIX_MULTIBAND_FIELD_SMOKE=1)
    add_custom_command(TARGET ARMixConsole POST_BUILD
      COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:ARMixConsole>"
              "-DEVIDENCE=${CMAKE_BINARY_DIR}/multiband-qualification"
              "-DSOURCE=${ARMIX_BUILD_SOURCE_SHA}"
              -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyMultibandField.cmake"
      VERBATIM)
  endif()
endif()
if(WIN32 AND "$ENV{FIELD_PREVIEW}" STREQUAL "true")
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_DLMS_FIELD_SMOKE=1)
  add_custom_command(TARGET ARMixConsole POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:ARMixConsole>"
            "-DEVIDENCE=${CMAKE_BINARY_DIR}/dlms-qualification"
            "-DSOURCE=${ARMIX_BUILD_SOURCE_SHA}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyDlmsField.cmake"
    VERBATIM)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_FORGE_FIELD_SMOKE=1)
  add_custom_command(TARGET ARMixConsole POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:ARMixConsole>"
            "-DEVIDENCE=${CMAKE_BINARY_DIR}/forge-qualification"
            "-DSOURCE=${ARMIX_BUILD_SOURCE_SHA}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyForgeField.cmake"
    VERBATIM)
endif()
if(WIN32 AND ARMIX_NATIVE_BENDER_CANDIDATE AND "$ENV{FIELD_PREVIEW}" STREQUAL "true")
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_BENDER_FIELD_SMOKE=1)
  add_custom_command(TARGET ARMixConsole POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DAPP=$<TARGET_FILE:ARMixConsole>"
            "-DEVIDENCE=${CMAKE_BINARY_DIR}/flux-qualification"
            "-DSOURCE=${ARMIX_BUILD_SOURCE_SHA}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/VerifyFluxField.cmake"
    VERBATIM)
endif()
# Keep the native caption / About version aligned with the exact release
# artifact. The release controller validates and passes ARMIX_RELEASE_TAG
# BEFORE the tag is published; an existing checkout of a release tag is also
# supported. All other builds are visibly marked dev, never as a release.
# The Beta.7 Native profile admits the previously merged Multiband engine.
# Those two explicit identities are verified by the exact-source gates below;
# all ordinary/WebView paths retain their existing default and public exclusions.
if(ARMIX_NATIVE_MULTIBAND_CANDIDATE AND
   NOT (ARMIX_NATIVE_WEBVIEW_FREE AND
        (ARMIX_NATIVE_WINDOWS_RC OR ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG)) AND
   (ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC OR
    ((ARMIX_NATIVE_MIXER_PILOT OR ARMIX_NATIVE_MIXER_PRIMARY) AND
     NOT (ARMIX_NATIVE_WEBVIEW_FREE AND "$ENV{FIELD_PREVIEW}" STREQUAL "true"))))
  message(FATAL_ERROR "Multiband requires a qualified Native Beta.7 or private FIELD profile")
endif()
if(ARMIX_RELEASE_TAG MATCHES "^v0[.]5[.]0-beta[.][456]$")
  if(NOT WIN32 OR NOT ARMIX_BROWSER_WORKSPACE OR NOT ARMIX_NATIVE_BENDER_CANDIDATE OR
     ARMIX_NATIVE_MIXER_PRIMARY OR ARMIX_NATIVE_MIXER_PILOT)
    message(FATAL_ERROR "WebView installer beta requires the native FLUX FX and Browser workspace")
  endif()
elseif(ARMIX_NATIVE_BENDER_CANDIDATE AND
       ((ARMIX_RELEASE_TAG AND NOT ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG) OR
        ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC))
  message(FATAL_ERROR "FLUX requires an explicitly admitted Windows installer profile")
endif()
if(ARMIX_NATIVE_OPTIC_CANDIDATE AND (ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC))
  message(FATAL_ERROR "OPTIC is a private FIELD candidate, not public-release admitted")
endif()
string(REPLACE "." "\\." ARMIX_ESCAPED_PROJECT_VERSION "${PROJECT_VERSION}")
set(ARMIX_RELEASE_TAG_PATTERN "^v${ARMIX_ESCAPED_PROJECT_VERSION}-alpha\\.[0-9]+$")
set(ARMIX_APP_VERSION "${PROJECT_VERSION}-dev")
option(ARMIX_M9_PRIVATE_RC "Version the private M9 Windows release candidate" OFF)
if(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE AND (ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC))
  message(FATAL_ERROR "Dynamic EQ is private candidate, not public-release admitted")
endif()
if(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE AND (ARMIX_NATIVE_MIXER_PILOT OR ARMIX_NATIVE_MIXER_PRIMARY)
   AND NOT (ARMIX_NATIVE_WEBVIEW_FREE AND "$ENV{FIELD_PREVIEW}" STREQUAL "true"))
  message(FATAL_ERROR "Dynamic EQ requires a private WebView or browser-free FIELD profile")
endif()
unset(ARMIX_M9_RC_APP_VERSION CACHE)
unset(ARMIX_M9_PUBLIC_APP_VERSION CACHE)
unset(ARMIX_WEBVIEW_PUBLIC_APP_VERSION CACHE)
unset(ARMIX_NATIVE_WINDOWS_RC_APP_VERSION CACHE)
if(ARMIX_M9_PRIVATE_RC)
  if(NOT ARMIX_M9_BETA_QUALIFICATION OR ARMIX_RELEASE_TAG OR
     NOT PROJECT_VERSION STREQUAL "0.5.0")
    message(FATAL_ERROR "Private M9 RC identity requires the untagged M9 qualification profile")
  endif()
  # beta.0 intentionally precedes the first official beta.1. Do not tag or feed it.
  set(ARMIX_APP_VERSION "${PROJECT_VERSION}-beta.0")
  set(ARMIX_M9_RC_APP_VERSION "${ARMIX_APP_VERSION}" CACHE INTERNAL "Private M9 RC app version")
elseif(ARMIX_NATIVE_WINDOWS_RC)
  armix_check_native_windows_rc_context("${ARMIX_BUILD_SOURCE_SHA}")
  set(ARMIX_APP_VERSION "$ENV{ARMIX_NATIVE_RC_VERSION}")
  set(ARMIX_NATIVE_WINDOWS_RC_APP_VERSION "${ARMIX_APP_VERSION}" CACHE INTERNAL "Native Windows RC identity")
elseif(ARMIX_RELEASE_TAG STREQUAL "v0.5.0-beta.1")
  if(NOT PROJECT_VERSION STREQUAL "0.5.0" OR NOT ARMIX_M9_BETA_QUALIFICATION)
    message(FATAL_ERROR "Beta.1 must use the verified M9 profile")
  endif()
  include(cmake/M9BetaQualification.cmake)
  armix_check_m9_public_context()
  set(ARMIX_APP_VERSION "0.5.0-beta.1")
  set(ARMIX_M9_PUBLIC_APP_VERSION "${ARMIX_APP_VERSION}" CACHE INTERNAL "Public M9 application identity")
elseif(ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG)
  armix_check_native_windows_public_context("${ARMIX_BUILD_SOURCE_SHA}")
  string(SUBSTRING "${ARMIX_RELEASE_TAG}" 1 -1 ARMIX_APP_VERSION)
elseif(ARMIX_RELEASE_TAG MATCHES "^v0[.]5[.]0-beta[.][23456]$")
  set(browser_public_ref "refs/heads/releases/alpha/${ARMIX_RELEASE_TAG}")
  if(NOT PROJECT_VERSION STREQUAL "0.5.0" OR NOT WIN32 OR
     NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_GENERATOR_PLATFORM STREQUAL "x64" OR
     (ARMIX_RELEASE_TAG STREQUAL "v0.5.0-beta.2" AND NOT BUILD_TESTING) OR
     NOT "$ENV{GITHUB_ACTIONS}" STREQUAL "true" OR
     NOT "$ENV{GITHUB_EVENT_NAME}" STREQUAL "workflow_dispatch" OR
     NOT "$ENV{GITHUB_REPOSITORY}" STREQUAL "masarray/arsonmix" OR
     NOT "$ENV{GITHUB_REF}" STREQUAL "${browser_public_ref}" OR
     NOT "$ENV{GITHUB_WORKFLOW_REF}" STREQUAL "masarray/arsonmix/.github/workflows/alpha-preview-publish.yml@${browser_public_ref}" OR
     NOT "$ENV{GITHUB_SHA}" STREQUAL "${ARMIX_BUILD_SOURCE_SHA}" OR
     NOT "$ENV{FIELD_PREVIEW}" STREQUAL "" OR ARMIX_M9_BETA_QUALIFICATION OR
     ARMIX_NATIVE_MIXER_PILOT OR ARMIX_NATIVE_MIXER_PRIMARY OR
     ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD)
    message(FATAL_ERROR "WebView beta requires exact Windows publisher context; only Beta.2 requires BUILD_TESTING")
  endif()
  foreach(feature IN ITEMS ARMIX_NATIVE_ANTIVALS_CANDIDATE ARMIX_NATIVE_RAPPSON_CANDIDATE
    ARMIX_NATIVE_HARMONY_V2_CANDIDATE ARMIX_NATIVE_ENHANCER_CANDIDATE
    ARMIX_NATIVE_LIMITER_CANDIDATE ARMIX_NATIVE_KEYCONTROL_CANDIDATE ARMIX_SONKU_NATIVE_GUI_PILOT
    ARMIX_SONKU_APPROVED_P99_MAIN ARMIX_IMMERSIB_RELEASE_CANDIDATE)
    if(NOT ${feature})
      message(FATAL_ERROR "Beta.2 requires ${feature}")
    endif()
  endforeach()
  get_cmake_property(browser_public_flags CACHE_VARIABLES)
  foreach(flag IN LISTS browser_public_flags)
    if(flag MATCHES "^ARMIX_SONKU_EXPERIMENTAL_" AND ${flag})
      message(FATAL_ERROR "Beta.2 excludes research option ${flag}")
    endif()
  endforeach()
  if((NOT ARMIX_RELEASE_TAG STREQUAL "v0.5.0-beta.2" AND NOT ARMIX_BROWSER_WORKSPACE) OR
     (ARMIX_RELEASE_TAG STREQUAL "v0.5.0-beta.2" AND ARMIX_BROWSER_WORKSPACE))
    message(FATAL_ERROR "Browser runtime must match the exact Windows beta profile")
  endif()
  string(SUBSTRING "${ARMIX_RELEASE_TAG}" 1 -1 ARMIX_APP_VERSION)
  set(ARMIX_WEBVIEW_PUBLIC_APP_VERSION "${ARMIX_APP_VERSION}" CACHE INTERNAL "WebView public application identity")
elseif(ARMIX_RELEASE_TAG)
  # M9 qualification is not permission to ship new combined binaries.
  if(ARMIX_NATIVE_RAPPSON_CANDIDATE OR ARMIX_NATIVE_ANTIVALS_CANDIDATE OR ARMIX_NATIVE_HARMONY_V2_CANDIDATE OR ARMIX_SONKU_NATIVE_GUI_PILOT)
    message(FATAL_ERROR "M9 new FX public admission requires reviewed license, exact RC and physical qualification")
  endif()
  if(NOT ARMIX_RELEASE_TAG MATCHES "${ARMIX_RELEASE_TAG_PATTERN}")
    message(FATAL_ERROR "ARMIX_RELEASE_TAG must match v${PROJECT_VERSION}-alpha.N")
  endif()
  string(SUBSTRING "${ARMIX_RELEASE_TAG}" 1 -1 ARMIX_APP_VERSION)
else()
  execute_process(
    COMMAND git describe --tags --exact-match --match "v${PROJECT_VERSION}-alpha.*" HEAD
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE ARMIX_EXACT_SOURCE_TAG
    OUTPUT_STRIP_TRAILING_WHITESPACE
    RESULT_VARIABLE ARMIX_EXACT_TAG_STATUS ERROR_QUIET)
  if(NOT ARMIX_NATIVE_WEBVIEW_FREE AND ARMIX_EXACT_TAG_STATUS EQUAL 0 AND
     ARMIX_EXACT_SOURCE_TAG MATCHES "${ARMIX_RELEASE_TAG_PATTERN}")
    string(SUBSTRING "${ARMIX_EXACT_SOURCE_TAG}" 1 -1 ARMIX_APP_VERSION)
  elseif(ARMIX_BUILD_SOURCE_SHA MATCHES "^[0-9a-f]+$")
    string(SUBSTRING "${ARMIX_BUILD_SOURCE_SHA}" 0 8 ARMIX_BUILD_SHORT_SHA)
    set(ARMIX_APP_VERSION "${PROJECT_VERSION}-dev+g${ARMIX_BUILD_SHORT_SHA}")
  endif()
endif()
message(STATUS "ArSonMix executable version: ${ARMIX_APP_VERSION}")
# One JUCE mixer/PCM host on all three desktops. Device backends are OS owned.
target_compile_definitions(ARMixConsole PRIVATE
    JUCE_WEB_BROWSER=${ARMIX_HAS_WEB_BROWSER}
    JUCE_USE_CURL=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_APPLICATION_NAME_STRING="AR MIX Studio"
    JUCE_APPLICATION_VERSION_STRING="${ARMIX_APP_VERSION}"
    ARMIX_BUILD_SOURCE_SHA="${ARMIX_BUILD_SOURCE_SHA}"
    ARMIX_GFX_EMBED_PNG_SKINS=1
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_DIRECTIONAL_RT}>:ARMIX_SONKU_EXPERIMENTAL_DIRECTIONAL_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT}>:ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT}>:SONKU_P7_MEASURED_ELEVATION_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT}>:SONKU_P71_DIRECT_XYZ_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT}>:SONKU_P72_NATIVE_XYZ_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_MUSIC_SAFE}>:SONKU_P75_MUSIC_SAFE_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P8_TRANSPARENT_BASS}>:SONKU_P80_TRANSPARENT_BASS_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P82_ROOM}>:SONKU_P82_MULTIBAND_ROOM_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT}>:SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT}>:SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT}>:SONKU_P85_WORLD_COHERENCE_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT}>:SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT}>:SONKU_P87_MUSIC_BODY_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT}>:SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT}>:SONKU_P89_DEPTH_COHERENCE_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT}>:ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT}>:SONKU_P90_TRUE_EXTERNAL_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH}>:SONKU_P94_FRONT_BACK_DEPTH_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH}>:ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE}>:ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE}>:SONKU_P95_MUSICAL_PRESENCE_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT}>:SONKU_P96_DISTANCE_REINFORCEMENT_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT}>:ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT}>:SONKU_P97_STAGE_IMPACT_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT}>:ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING}>:SONKU_P98_SCENE_VOICING_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING}>:ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH}>:SONKU_P99_MUSICAL_VOCAL_DEPTH_RESEARCH=1>
    $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH}>:ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH=1>)
# Approved SonKu P9.9 stereo-orbit engine. Product-local (8D-SonKu only),
# not a global research gate: tests and other products retain their own flags.
# CMake cache option can be OFF to build the previous v2 production default.
option(ARMIX_SONKU_APPROVED_P99_MAIN
       "Ship the user-listening-approved SonKu P9.9 in ARMixConsole only" ON)
option(ARMIX_M9_BETA_QUALIFICATION "Validate private M9 Windows qualification flags" OFF)
if(ARMIX_M9_BETA_QUALIFICATION)
  include(cmake/M9BetaQualification.cmake)
  armix_check_m9_beta_qualification()
  # A valid bundle can still be the wrong GUI. Compare with the exact owner FIELD.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_m9_mixer_gui.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/config/m9-approved-mixer-gui.json")
  set(ARMIX_M9_GUI_REFERENCE_SOURCE "" CACHE PATH "Separate clean owner FIELD source checkout")
  if(NOT IS_DIRECTORY "${ARMIX_M9_GUI_REFERENCE_SOURCE}")
    message(FATAL_ERROR "M9 Windows qualification needs the pinned FIELD GUI reference checkout")
  endif()
  execute_process(
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/scripts/verify_m9_mixer_gui.py"
            "${ARMIX_APPROVED_GUI_DIR}" --reference-source "${ARMIX_M9_GUI_REFERENCE_SOURCE}"
    COMMAND_ERROR_IS_FATAL ANY)
  # Check the actual registry compiled into ARMixConsole, not a test-only copy.
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_M9_BETA_QUALIFICATION=1)
endif()
if(ARMIX_SONKU_APPROVED_P99_MAIN)
  target_compile_definitions(ARMixConsole PRIVATE
    ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
    SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
    SONKU_P71_DIRECT_XYZ_RESEARCH=1
    SONKU_P72_NATIVE_XYZ_RT=1
    SONKU_P75_MUSIC_SAFE_RESEARCH=1
    SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
    SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
    SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
    SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
    SONKU_P85_WORLD_COHERENCE_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
    SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1
    SONKU_P87_MUSIC_BODY_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT=1
    SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT=1
    SONKU_P89_DEPTH_COHERENCE_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT=1
    SONKU_P90_TRUE_EXTERNAL_RESEARCH=1
    SONKU_P94_FRONT_BACK_DEPTH_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH=1
    ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE=1
    SONKU_P95_MUSICAL_PRESENCE_RESEARCH=1
    SONKU_P96_DISTANCE_REINFORCEMENT_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT=1
    SONKU_P97_STAGE_IMPACT_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT=1
    SONKU_P98_SCENE_VOICING_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING=1
    SONKU_P99_MUSICAL_VOCAL_DEPTH_RESEARCH=1
    ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH=1)
endif()
if(ARMIX_IMMERSIB_RELEASE_CANDIDATE)
  if(NOT ARMIX_SONKU_APPROVED_P99_MAIN)
    message(FATAL_ERROR "ImmerSIB RC requires the approved SonKu P9.9 foundation")
  endif()
  target_compile_definitions(ARMixConsole PRIVATE
      ARMIX_IMMERSIB_RELEASE_CANDIDATE=1
      SONKU_IMMERSIB_P99_VOCAL_ROOM_RESEARCH=1)
  if(ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH)
    target_compile_definitions(ARMixConsole PRIVATE
        ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH=1)
    if(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH)
      target_compile_definitions(ARMixConsole PRIVATE ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH=1)
    endif()
  endif()
endif()

if(WIN32)
  # ASIO/WASAPI remain independent of the optional Windows browser loader.
  target_compile_definitions(ARMixConsole PRIVATE
      JUCE_USE_WIN_WEBVIEW2=${ARMIX_HAS_WEB_BROWSER}
      JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=${ARMIX_HAS_WEB_BROWSER}
      JUCE_ASIO=1 JUCE_WASAPI=1 JUCE_DIRECTSOUND=1)
  # Dedicated INITGUID TU supplies PKEY_AudioEndpoint_FormFactor and
  # PKEY_AudioEngine_DeviceFormat to the Windows MMDevice discovery path.
  target_sources(ARMixConsole PRIVATE engine/device/WindowsAudioPropertyKeys.cpp
      src/NativeFxWin32Owner.cpp)
  target_link_libraries(ARMixConsole PRIVATE ole32 uuid advapi32 dwmapi comctl32 setupapi cfgmgr32)
endif()

target_link_libraries(ARMixConsole PRIVATE
    ARMixAssets
    juce::juce_gui_extra
    juce::juce_audio_utils
    juce::juce_audio_processors
    juce::juce_cryptography
    juce::juce_audio_devices
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

include(CTest)
option(ARMIX_TITANIUM_COMP_TEST "Build the standalone native Titanium Compressor factory and render probe" OFF)
if(ARMIX_TITANIUM_COMP_TEST)
  if(NOT ARMIX_NATIVE_MIXER_PRIMARY)
    message(FATAL_ERROR "Titanium Compressor probe requires the native primary profile")
  endif()
  enable_testing()
  add_executable(ARMixTitaniumCompressorProbe tests/native_titanium_compressor_probe.cpp
    src/NativeTitaniumCompressorEditor.cpp)
  target_compile_features(ARMixTitaniumCompressorProbe PRIVATE cxx_std_20)
  target_compile_definitions(ARMixTitaniumCompressorProbe PRIVATE ARMIX_NATIVE_TITANIUM_COMP=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ARMixTitaniumCompressorProbe PRIVATE ARMixTitaniumCompArtwork NativeMixerArtwork
    juce::juce_gui_basics juce::juce_audio_processors)
  add_test(NAME TitaniumCompressorNativeFactoryAndAcceptedState COMMAND ARMixTitaniumCompressorProbe)
endif()
option(ARMIX_TITANIUM_EQ_TEST "Build the standalone native Titanium EQ factory and PCM-bank probe" OFF)
if(ARMIX_TITANIUM_EQ_TEST)
  if(NOT ARMIX_NATIVE_MIXER_PRIMARY)
    message(FATAL_ERROR "Titanium EQ probe requires the native primary profile")
  endif()
  enable_testing()
  add_executable(ARMixTitaniumEqProbe tests/native_titanium_eq_probe.cpp
    src/NativeTitaniumEqEditor.cpp)
  target_compile_features(ARMixTitaniumEqProbe PRIVATE cxx_std_20)
  target_compile_definitions(ARMixTitaniumEqProbe PRIVATE ARMIX_NATIVE_TITANIUM_EQ=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ARMixTitaniumEqProbe PRIVATE ARMixTitaniumEqArtwork NativeMixerArtwork
    juce::juce_gui_basics juce::juce_audio_processors)
  add_test(NAME TitaniumEqNativeFactoryAndAtomicBank COMMAND ARMixTitaniumEqProbe)
endif()
# Owner audition only: the existing official FIELD lane exports ENV and
# explicitly configures BUILD_TESTING=OFF. A recycled cache may not leak
# this sonic profile into a tagged, qualification, or normal test build.
set(_armix_immersib_balance_default OFF)
if(WIN32 AND MSVC AND "$ENV{FIELD_PREVIEW}" STREQUAL "true" AND ARMIX_IMMERSIB_RELEASE_CANDIDATE)
  set(_armix_immersib_balance_default ON)
endif()
option(ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD "Audition unapproved ImmerSIB Natural Balance in Windows FIELD"
       ${_armix_immersib_balance_default})
if(ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD)
  if(NOT _armix_immersib_balance_default OR BUILD_TESTING OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8
     OR NOT ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH OR ARMIX_RELEASE_TAG
     OR ARMIX_M9_PRIVATE_RC OR ARMIX_M9_BETA_QUALIFICATION OR NOT ARMIX_APP_VERSION MATCHES "-dev($|\\+)")
    message(FATAL_ERROR "ImmerSIB Natural Balance is an untagged x64 MSVC FIELD-only audition, never FAT/release")
  endif()
  set(_armix_immersib_balance_header "${CMAKE_CURRENT_SOURCE_DIR}/engine/builtin_fx/immersib_audition/ImmerSIBNaturalBalanceField.h")
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD=1)
  target_compile_options(ARMixConsole PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/FI${_armix_immersib_balance_header}>")
  target_sources(ARMixConsole PRIVATE engine/builtin_fx/immersib_audition/ImmerSIBNaturalBalanceFieldIdentity.cpp)
  target_link_options(ARMixConsole PRIVATE "/INCLUDE:armix_immersib_natural_balance_field_identity")
  message(STATUS "ImmerSIB acoustic profile: NATURAL_BALANCE_PRIVATE_FIELD_AUDITION_V2")
endif()
unset(_armix_immersib_balance_default)
if(BUILD_TESTING AND WIN32)
  add_executable(ARMixApplicationInputCaptureTest tests/windows_application_audio_capture_test.cpp)
  target_compile_features(ARMixApplicationInputCaptureTest PRIVATE cxx_std_20)
  target_link_libraries(ARMixApplicationInputCaptureTest PRIVATE ole32 winmm)
  add_test(NAME ApplicationInputProcessIsolation COMMAND ARMixApplicationInputCaptureTest)
  set_tests_properties(ApplicationInputProcessIsolation PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 20)
endif()
option(ARMIX_DYNAMIC_EQ_FIELD_TEST "Explicit targeted native DEQ qualification alongside the FIELD app" OFF)
if(ARMIX_DYNAMIC_EQ_FIELD_TEST AND NOT ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
  message(FATAL_ERROR "Dynamic EQ FIELD test requires the native candidate")
endif()
if((BUILD_TESTING OR ARMIX_DYNAMIC_EQ_FIELD_TEST) AND ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE)
  enable_testing()
  add_executable(ARMixDynamicEqNativeTests engine/builtin_fx/dynamic_eq/DynamicEqEditorSmoke.cpp)
  target_compile_features(ARMixDynamicEqNativeTests PRIVATE cxx_std_20)
  # Standalone fixture needs only the shared caption button, not the app title/version chrome.
  target_compile_definitions(ARMixDynamicEqNativeTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 ARMIX_CAPTION_BUTTON_ONLY=1)
  if(MSVC)
    target_compile_options(ARMixDynamicEqNativeTests PRIVATE /utf-8)
  endif()
  target_link_libraries(ARMixDynamicEqNativeTests PRIVATE ARMixDynamicEqArtwork juce::juce_audio_processors juce::juce_gui_basics)
  add_test(NAME DynamicEqNativeEditorInteractionStateAndPCM COMMAND ARMixDynamicEqNativeTests)
endif()
if(BUILD_TESTING)
  add_executable(ARMixAfsV3CoreTests tests/afs_v3_core_test.cpp)
  target_compile_features(ARMixAfsV3CoreTests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(ARMixAfsV3CoreTests PRIVATE /UNDEBUG)
  else()
    target_compile_options(ARMixAfsV3CoreTests PRIVATE -UNDEBUG)
  endif()
  add_test(NAME AfsV3PrecisionPcmAndResponsiveGeometry COMMAND ARMixAfsV3CoreTests)
  add_executable(ARMixAfsSpectrumPresentationTests tests/afs_spectrum_presentation_test.cpp)
  target_compile_features(ARMixAfsSpectrumPresentationTests PRIVATE cxx_std_20)
  add_test(NAME AfsV3SpectrumPresentation COMMAND ARMixAfsSpectrumPresentationTests)
  add_executable(ARMixAfsAnalysisTests tests/afs_analysis_test.cpp)
  target_compile_features(ARMixAfsAnalysisTests PRIVATE cxx_std_20)
  add_test(NAME AfsAnalysisSynthetic COMMAND ARMixAfsAnalysisTests)
  find_package(Threads REQUIRED)
  add_executable(ARMixAfsRuntimeTests tests/afs_runtime_test.cpp)
  target_compile_features(ARMixAfsRuntimeTests PRIVATE cxx_std_20)
  target_link_libraries(ARMixAfsRuntimeTests PRIVATE Threads::Threads)
  add_test(NAME AfsRuntimeSynthetic COMMAND ARMixAfsRuntimeTests)
  # Explicit private profile only; no extra target in ordinary/public builds or FIELD.
  if(ARMIX_NATIVE_BENDER_CANDIDATE)
    add_subdirectory(tests/bender_native)
  endif()
  add_executable(ARMixMixerZoomPolicyTest tests/mixer_zoom_policy_test.cpp)
  target_compile_features(ARMixMixerZoomPolicyTest PRIVATE cxx_std_20)
  add_test(NAME MixerZoomPolicy COMMAND ARMixMixerZoomPolicyTest)
  add_test(NAME SonKuNativeGuiPilotSourceAndAssetContract
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/sonku_native_gui_pilot_contract.py")
  if(WIN32)
    include("${CMAKE_CURRENT_SOURCE_DIR}/tests/runtime_vst3_process/targets.cmake")
  endif()
  juce_add_console_app(ARMixHarmonyV2NativeTests PRODUCT_NAME "Harmony V2 Native Adapter and Editor")
  target_sources(ARMixHarmonyV2NativeTests PRIVATE tools/harmony-v2/verify_native.cpp)
  target_compile_features(ARMixHarmonyV2NativeTests PRIVATE cxx_std_20)
  target_compile_definitions(ARMixHarmonyV2NativeTests PRIVATE ARMIX_HARMONY_V2_NATIVE_EDITOR=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ARMixHarmonyV2NativeTests PRIVATE ARMixAssets juce::juce_audio_processors juce::juce_recommended_config_flags)
  add_test(NAME HarmonyV2NativeAdapterAndEditor COMMAND ARMixHarmonyV2NativeTests)
  add_executable(ARMixAutoDuckerCoreTests tests/auto_ducker_core_test.cpp)
  target_compile_features(ARMixAutoDuckerCoreTests PRIVATE cxx_std_20)
  add_test(NAME NativeAutoDuckerCoreTimingStereoAndKeyLoss COMMAND ARMixAutoDuckerCoreTests)
  # Pure-C++ P0 audio-continuity gate: display idle must never reset MAIN.
  add_executable(ARMixAudioContinuityPolicyTests tests/audio_continuity_policy_test.cpp)
  target_compile_features(ARMixAudioContinuityPolicyTests PRIVATE cxx_std_20)
  add_test(NAME P0DisplayIdlePreservesAudioAndDeviceRecoveryIntent COMMAND ARMixAudioContinuityPolicyTests)
  add_executable(ARMixAssistantContextCadenceTests tests/assistant_context_cadence_test.cpp)
  target_compile_features(ARMixAssistantContextCadenceTests PRIVATE cxx_std_20)
  add_test(NAME NativeAssistantContextQuietMicEvidence COMMAND ARMixAssistantContextCadenceTests)
  juce_add_console_app(ARMixFactoryFxRegistryTests PRODUCT_NAME "ArSonMix Factory FX Integrity Tests")
  target_sources(ARMixFactoryFxRegistryTests PRIVATE tests/factory_fx_registry_test.cpp src/FactoryFxRegistry.h)
  target_link_libraries(ARMixFactoryFxRegistryTests PRIVATE juce::juce_core juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixFactoryFxRegistryTests PRIVATE cxx_std_20)
  add_test(NAME FactoryFxVerifiedManifestAndNegativePathGate COMMAND ARMixFactoryFxRegistryTests)
  # Explicit FactoryFX candidate probe: opt-in target, no network or vendor
  # DLL execution in the ordinary CTest/build or product application.
  if(WIN32)
    juce_add_console_app(ARMixFactoryFxHostProbe PRODUCT_NAME "ArSonMix Factory FX Host Probe")
    set_target_properties(ARMixFactoryFxHostProbe PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_sources(ARMixFactoryFxHostProbe PRIVATE tests/factory_fx_host_probe.cpp src/VstBusLayout.h)
    target_include_directories(ARMixFactoryFxHostProbe PRIVATE "${JUCE_ROOT}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
    target_compile_features(ARMixFactoryFxHostProbe PRIVATE cxx_std_20)
    target_compile_definitions(ARMixFactoryFxHostProbe PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(ARMixFactoryFxHostProbe PRIVATE juce::juce_audio_processors juce::juce_gui_basics juce::juce_cryptography juce::juce_recommended_config_flags)
  endif()
  # Real native reverb/ArSonVerb core: JUCE host, PCM ACK, state/negative restore.
  juce_add_console_app(ARMixNativeVocalReverbTests PRODUCT_NAME
      "ArSonMix Vocal Reverb Native DSP and Session Tests")
  target_sources(ARMixNativeVocalReverbTests PRIVATE tests/native_vocal_reverb_test.cpp)
  target_link_libraries(ARMixNativeVocalReverbTests PRIVATE
      ARMixArVerbCore juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_link_libraries(ARMixNativeVocalReverbTests PRIVATE ARMixReverbInterFont)
  target_compile_definitions(ARMixNativeVocalReverbTests PRIVATE
      ARMIX_REVERB_INTER_EMBEDDED=1)
  target_compile_features(ARMixNativeVocalReverbTests PRIVATE cxx_std_20)
  add_test(NAME NativeVocalReverbSourcePCMParameterAckAndState
      COMMAND ARMixNativeVocalReverbTests)
  add_executable(ARMixAlosisReverbTests tests/alosis_reverb_core_test.cpp)
  target_link_libraries(ARMixAlosisReverbTests PRIVATE ARMixArVerbCore)
  target_compile_features(ARMixAlosisReverbTests PRIVATE cxx_std_17)
  add_test(NAME AlosisReverbDryTransparencyAndVocalTail COMMAND ARMixAlosisReverbTests)
  # Pinned upstream regression, no JUCE dependency.
  add_executable(ARMixArVerbCoreRegression third_party/arsonverb/tests/test_reverb.cpp)
  target_link_libraries(ARMixArVerbCoreRegression PRIVATE ARMixArVerbCore)
  target_compile_features(ARMixArVerbCoreRegression PRIVATE cxx_std_17)
  add_test(NAME ArSonVerbPinnedV101CoreRegression COMMAND ARMixArVerbCoreRegression)
  # Original pinned upstream v1.0.1 sonic/RT tests run as-is, no hand-
  # rewritten "equivalent" tests and no proprietary DSP/IR dependency.
  set(ARMIX_ARVERB_UPSTREAM_TESTS
      test_contract test_audio_regression test_stress test_sonic_structure
      test_algorithms test_mix_air test_rt60_tail test_preset_transition test_angelic_mastering)
  foreach(arverb_test IN LISTS ARMIX_ARVERB_UPSTREAM_TESTS)
    add_executable(ARMixArVerb_${arverb_test}
        third_party/arsonverb/tests/${arverb_test}.cpp)
    target_link_libraries(ARMixArVerb_${arverb_test} PRIVATE ARMixArVerbCore)
    target_compile_features(ARMixArVerb_${arverb_test} PRIVATE cxx_std_17)
    add_test(NAME ArSonVerbPinned_${arverb_test}
        COMMAND ARMixArVerb_${arverb_test})
  endforeach()

  # M4: fixture processor goes through the SAME native FX descriptor path.
  # Remains part of the existing Windows native mixer qualification build.
  juce_add_console_app(ARMixNativeFxExtensionTests PRODUCT_NAME "ArSonMix Native FX Host Extension Tests")
  target_sources(ARMixNativeFxExtensionTests PRIVATE
      tests/native_fx_registry_extension_test.cpp src/NativeBuiltInFx.h)
  target_link_libraries(ARMixNativeFxExtensionTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_link_libraries(ARMixNativeFxExtensionTests PRIVATE ARMixArVerbCore)
  target_compile_features(ARMixNativeFxExtensionTests PRIVATE cxx_std_20)
  if(ARMIX_NATIVE_ANTIVALS_CANDIDATE)
    armix_enable_native_antivals(ARMixNativeFxExtensionTests)
  endif()
  # Isolated recipe lane tests the exact shipping SonKu state schema; normal M4
  # retains its historical v1/v2 coverage. No global research flags or publish identity.
  option(ARMIX_ASSISTANT_RECIPE_TEST_PRODUCT_SONKU "Use approved product SonKu flags in isolated recipe test" OFF)
  if(ARMIX_ASSISTANT_RECIPE_TEST_PRODUCT_SONKU AND ARMIX_SONKU_APPROVED_P99_MAIN)
    get_target_property(assistant_sonku_flags ARMixConsole COMPILE_DEFINITIONS)
    list(FILTER assistant_sonku_flags INCLUDE REGEX "^(ARMIX_SONKU_EXPERIMENTAL_|SONKU_P)")
    target_compile_definitions(ARMixNativeFxExtensionTests PRIVATE ${assistant_sonku_flags})
  endif()
  add_test(NAME M4NativeFxCatalogExtensionAndStatePreparation
      COMMAND ARMixNativeFxExtensionTests)
  add_test(NAME AssistantPortableRecipeNativeSettings
      COMMAND ARMixNativeFxExtensionTests --assistant-recipe)
  # Vocal Delay uses the same JUCE build and native editor regression in production.
  juce_add_console_app(ARMixNativeVocalDelayTests PRODUCT_NAME "ArSonMix Vocal Delay native editor")
  target_sources(ARMixNativeVocalDelayTests PRIVATE tests/vocal_delay_v2_juce_test.cpp)
  target_compile_features(ARMixNativeVocalDelayTests PRIVATE cxx_std_20)
  target_compile_definitions(ARMixNativeVocalDelayTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ARMixNativeVocalDelayTests PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
  add_test(NAME VocalDelayV2RealJuceAdapter COMMAND ARMixNativeVocalDelayTests)
  # One user-owned, effect-scoped library; not .smix or FX-chain .armix.
  # File IO is forbidden in the realtime PCM callback.
  juce_add_console_app(ARMixBuiltInFxPresetStoreTests PRODUCT_NAME "ArSonMix Native Built-in FX User Preset Store")
  target_sources(ARMixBuiltInFxPresetStoreTests PRIVATE
      tests/builtin_fx_user_preset_store_test.cpp src/BuiltInFxUserPresetStore.h)
  target_link_libraries(ARMixBuiltInFxPresetStoreTests PRIVATE
      juce::juce_core juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixBuiltInFxPresetStoreTests PRIVATE cxx_std_20)
  add_test(NAME BuiltInFxUserPresetNativePortableSaveAndRecovery COMMAND ARMixBuiltInFxPresetStoreTests)
  # Real JUCE adapters for all four built-in FX: capture ONLY accepted
  # settings, validate portable types and re-open .armixfx in another store.
  # Never serialize from a published callback or an offline browser fake.
  juce_add_console_app(ARMixBuiltInFxAcceptedSnapshotTests PRODUCT_NAME
      "ArSonMix Native Built-in FX Accepted Preset Snapshot Tests")
  target_sources(ARMixBuiltInFxAcceptedSnapshotTests PRIVATE
      tests/builtin_fx_accepted_snapshot_test.cpp
      src/BuiltInFxAcceptedSnapshot.h)
  target_link_libraries(ARMixBuiltInFxAcceptedSnapshotTests PRIVATE
      juce::juce_audio_processors juce::juce_cryptography
      juce::juce_recommended_config_flags)
  target_compile_features(ARMixBuiltInFxAcceptedSnapshotTests PRIVATE cxx_std_20)
  add_test(NAME BuiltInFxUserPresetFourRealJuceAdaptersAndColdReopen
      COMMAND ARMixBuiltInFxAcceptedSnapshotTests)

  if(ARMIX_IMMERSIB_RELEASE_CANDIDATE)
    # Real brand-specific JUCE FX, ACK, UI DPI, state and full PCM gates.
    juce_add_console_app(ARMixImerSipP92NativeTests
        PRODUCT_NAME "ImmerSIB Native Editor/State Tests")
    target_sources(ARMixImerSipP92NativeTests PRIVATE
        tests/imersip_p92_native_test.cpp)
    target_compile_features(ARMixImerSipP92NativeTests PRIVATE cxx_std_20)
    target_link_libraries(ARMixImerSipP92NativeTests PRIVATE
        ARMixAssets juce::juce_audio_processors
        juce::juce_recommended_config_flags)
    if(WIN32)
      target_sources(ARMixImerSipP92NativeTests PRIVATE src/NativeFxWin32Owner.cpp)
      target_link_libraries(ARMixImerSipP92NativeTests PRIVATE dwmapi)
    endif()
    get_target_property(IMMERSIB_RC_DEFINES ARMixConsole COMPILE_DEFINITIONS)
    # Native editor/state FAT has no WebView2 browser. Propagating the
    # app's GUI browser defines would compile juce_gui_extra WebView2.cpp
    # without its app-only SDK include path. Preserve exact PCM flags while
    # keeping browser integration in the separately built ARMixConsole.
    list(FILTER IMMERSIB_RC_DEFINES EXCLUDE REGEX
        "^JUCE_(WEB_BROWSER|USE_WIN_WEBVIEW2|USE_WIN_WEBVIEW2_WITH_STATIC_LINKING)(=|$)")
    target_compile_definitions(ARMixImerSipP92NativeTests
        PRIVATE ${IMMERSIB_RC_DEFINES})
    # Explicit profiling only: not built by default, not a timing CTest.
    # Reuse approved product-local P102.3 flags; don't benchmark retired P83.
    add_executable(ARMixImmerSIBP102CpuProfile EXCLUDE_FROM_ALL
        tools/immersib_p102_cpu_profile.cpp)
    target_compile_features(ARMixImmerSIBP102CpuProfile PRIVATE cxx_std_20)
    target_compile_definitions(ARMixImmerSIBP102CpuProfile
        PRIVATE ${IMMERSIB_RC_DEFINES})
    add_test(NAME NativeImmerSIBJucePresetACKStateAndBypass
        COMMAND ARMixImerSipP92NativeTests)
    add_test(NAME NativeSpatialLiveSaveReceipt
        COMMAND ARMixImerSipP92NativeTests --live-save-regression)
    add_executable(ARMixImmerSIBP99NativeSonicGate
        tests/immersib_p98_native_sonic_gate.cpp)
    target_compile_features(ARMixImmerSIBP99NativeSonicGate PRIVATE cxx_std_20)
    target_compile_definitions(ARMixImmerSIBP99NativeSonicGate
        PRIVATE ${IMMERSIB_RC_DEFINES}
        SONKU_IMMERSIB_PCM_DIAGNOSTICS=1)
    add_test(NAME NativeImmerSIBP99VocalRoomAndVenueGolden
        COMMAND ARMixImmerSIBP99NativeSonicGate)
    if(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH)
      add_executable(ARMixImmerSIBMusicalEqTests tests/immersib_fixed_pa_musical_eq_test.cpp)
      target_compile_features(ARMixImmerSIBMusicalEqTests PRIVATE cxx_std_20)
      target_compile_definitions(ARMixImmerSIBMusicalEqTests PRIVATE ${IMMERSIB_RC_DEFINES})
      add_test(NAME NativeImmerSIBFixedPaPlusMusicalEq COMMAND ARMixImmerSIBMusicalEqTests)
    endif()
    if(ARMIX_IMMERSIB_STAGE_MONITOR_RESEARCH)
      add_executable(ARMixImmerSIBFixedStageTests
          tests/immersib_fixed_stage_monitor_test.cpp)
      target_compile_features(ARMixImmerSIBFixedStageTests PRIVATE cxx_std_20)
      target_compile_definitions(ARMixImmerSIBFixedStageTests
          PRIVATE ${IMMERSIB_RC_DEFINES})
      add_test(NAME NativeImmerSIBFixedStageNoSpectralMaskingAndFullPCM
          COMMAND ARMixImmerSIBFixedStageTests)
    endif()
  endif()

  # Native 8D-SonKu non-JUCE measured-HRIR PCM and deterministic orbit fixture.
  add_executable(ARMixSonKuCoreTests tests/sonku_spatial_core_test.cpp)
  target_compile_features(ARMixSonKuCoreTests PRIVATE cxx_std_20)
  add_test(NAME NativeSonKuMeasuredBinauralDirectionalAndChunkParity COMMAND ARMixSonKuCoreTests)
  # P6 same core/PCM profile: no JUCE or SDK required for source regression.
  add_executable(ARMixSonKuP6PreparedTests tests/sonku_p6_realtime_quality_test.cpp)
  target_compile_features(ARMixSonKuP6PreparedTests PRIVATE cxx_std_20)
  add_test(NAME NativeSonKuP6PreparedRoomDirectionalAndChunkParity
      COMMAND ARMixSonKuP6PreparedTests)
  # Real JUCE processor: audio-applied ACK, v1/v2 state, corruption fences.
  juce_add_console_app(ARMixSonKuNativeStateTests PRODUCT_NAME "ArSonMix SonKu Native State Tests")
  target_sources(ARMixSonKuNativeStateTests PRIVATE tests/sonku_native_state_test.cpp)
  target_link_libraries(ARMixSonKuNativeStateTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixSonKuNativeStateTests PRIVATE cxx_std_20)
  # Compile and test the same opt-in native profile in the actual JUCE
  # adapter when a deliberately qualified experimental build requests it.
  if(ARMIX_SONKU_EXPERIMENTAL_DIRECTIONAL_RT)
    target_compile_definitions(ARMixSonKuNativeStateTests PRIVATE
        ARMIX_SONKU_EXPERIMENTAL_DIRECTIONAL_RT=1)
  endif()
  add_test(NAME NativeSonKuSessionV1V2AndAudioAppliedAck
      COMMAND ARMixSonKuNativeStateTests)

  # The approved P99 product uses target-local flags, not the global
  # experimental cache ladder. Register the real P90 native adapter test
  # in normal product FAT too, without enabling any research build flags.
  if(ARMIX_SONKU_APPROVED_P99_MAIN AND NOT ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT)
    juce_add_console_app(ARMixSonKuP90NativeTests
        PRODUCT_NAME "ArSonMix SonKu P90 JUCE State Tests")
    target_sources(ARMixSonKuP90NativeTests PRIVATE tests/sonku_p90_native_juce_v11_test.cpp)
    target_compile_features(ARMixSonKuP90NativeTests PRIVATE cxx_std_20)
    target_link_libraries(ARMixSonKuP90NativeTests PRIVATE
        juce::juce_audio_processors juce::juce_recommended_config_flags)
    get_target_property(SONKU_PRODUCT_TEST_DEFINES ARMixConsole COMPILE_DEFINITIONS)
    list(FILTER SONKU_PRODUCT_TEST_DEFINES EXCLUDE REGEX
        "^JUCE_(WEB_BROWSER|USE_WIN_WEBVIEW2|USE_WIN_WEBVIEW2_WITH_STATIC_LINKING)(=|$)")
    target_compile_definitions(ARMixSonKuP90NativeTests PRIVATE ${SONKU_PRODUCT_TEST_DEFINES})
    add_test(NAME NativeSonKuP90JuceV11AppliedAckAndLegacyRestore
        COMMAND ARMixSonKuP90NativeTests)
  endif()

  # P7.2 native real-time 3D is never required in production: its test
  # binaries, large measured elevation bank and v3 schema are built ONLY
  # when explicitly opted in. Reuse the exact existing JUCE processor.
  if(ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT)
    add_executable(ARMixSonKuP72SourceTests
        tests/sonku_p72_realtime_xyz_test.cpp)
    target_compile_features(ARMixSonKuP72SourceTests PRIVATE cxx_std_20)
    target_compile_definitions(ARMixSonKuP72SourceTests PRIVATE
        SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
        SONKU_P71_DIRECT_XYZ_RESEARCH=1
        SONKU_P72_NATIVE_XYZ_RT=1)
    add_test(NAME NativeSonKuP72AtomicXyzLiveEditSource
        COMMAND ARMixSonKuP72SourceTests)

    juce_add_console_app(ARMixSonKuP72NativeTests
        PRODUCT_NAME "ArSonMix SonKu P72 Native XYZ Tests")
    target_sources(ARMixSonKuP72NativeTests PRIVATE
        tests/sonku_p72_native_juce_xyz_test.cpp)
    target_link_libraries(ARMixSonKuP72NativeTests PRIVATE
        juce::juce_audio_processors juce::juce_recommended_config_flags)
    target_compile_features(ARMixSonKuP72NativeTests PRIVATE cxx_std_20)
    target_compile_definitions(ARMixSonKuP72NativeTests PRIVATE
        ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
        SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
        SONKU_P71_DIRECT_XYZ_RESEARCH=1
        SONKU_P72_NATIVE_XYZ_RT=1)
    add_test(NAME NativeSonKuP72JuceV3XyzLiveAckV1V2Restore
        COMMAND ARMixSonKuP72NativeTests)
    if(ARMIX_SONKU_EXPERIMENTAL_MUSIC_SAFE)
      # The executable and THIS actual JUCE adapter run the identical P7.5 DSP.
      target_compile_definitions(ARMixSonKuP72NativeTests PRIVATE
          SONKU_P75_MUSIC_SAFE_RESEARCH=1)
      add_executable(ARMixSonKuP75MusicIntegrityTests
          tests/sonku_p75_stereo_integrity_test.cpp)
      target_compile_features(ARMixSonKuP75MusicIntegrityTests PRIVATE cxx_std_20)
      target_compile_definitions(ARMixSonKuP75MusicIntegrityTests PRIVATE
          SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
          SONKU_P71_DIRECT_XYZ_RESEARCH=1
          SONKU_P72_NATIVE_XYZ_RT=1
          SONKU_P75_MUSIC_SAFE_RESEARCH=1)
      add_test(NAME NativeSonKuP75MusicStereoPhaseNoNullAndChunkParity
          COMMAND ARMixSonKuP75MusicIntegrityTests)
      if(ARMIX_SONKU_EXPERIMENTAL_P8_TRANSPARENT_BASS)
        # The native JUCE adapter and the PCM fixture must compile identical
        # P8 DSP flags. The default P7.5/ship branch retains its original DSP.
        target_compile_definitions(ARMixSonKuP72NativeTests PRIVATE
            SONKU_P80_TRANSPARENT_BASS_RESEARCH=1)
        add_executable(ARMixSonKuP80TonalEvidenceTests
            tests/sonku_p80_tonal_room_evidence_test.cpp)
        target_compile_features(ARMixSonKuP80TonalEvidenceTests PRIVATE cxx_std_20)
        target_compile_definitions(ARMixSonKuP80TonalEvidenceTests PRIVATE
            SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
            SONKU_P71_DIRECT_XYZ_RESEARCH=1
            SONKU_P72_NATIVE_XYZ_RT=1
            SONKU_P75_MUSIC_SAFE_RESEARCH=1
            SONKU_P80_TRANSPARENT_BASS_RESEARCH=1)
        add_test(NAME NativeSonKuP80TransparentBassStereoPhaseAndRoomDiagnostic
            COMMAND ARMixSonKuP80TonalEvidenceTests)
        if(ARMIX_SONKU_EXPERIMENTAL_P82_ROOM)
          # This is the actual live JUCE SonKu instance, not an offline
          # room-only approximation. Preserve P8.1 as an unmodified fallback.
          target_compile_definitions(ARMixSonKuP72NativeTests PRIVATE
              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1)
          target_compile_definitions(ARMixSonKuP80TonalEvidenceTests PRIVATE
              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1)
          add_executable(ARMixSonKuP82RoomTests
              tests/sonku_p82_sixsurface_multiband_room_test.cpp)
          target_compile_features(ARMixSonKuP82RoomTests PRIVATE cxx_std_20)
          target_compile_definitions(ARMixSonKuP82RoomTests PRIVATE
              SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
              SONKU_P71_DIRECT_XYZ_RESEARCH=1
              SONKU_P72_NATIVE_XYZ_RT=1
              SONKU_P75_MUSIC_SAFE_RESEARCH=1
              SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1)
          add_test(NAME NativeSonKuP82SixWallThreeBandRoomTimingDecayAndParity
              COMMAND ARMixSonKuP82RoomTests)
          if(ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT)
            add_executable(ARMixSonKuP83LiveSourceTests
                tests/sonku_p83_live_scene_edit_test.cpp)
            target_compile_features(ARMixSonKuP83LiveSourceTests PRIVATE cxx_std_20)
            target_compile_definitions(ARMixSonKuP83LiveSourceTests PRIVATE
                SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                SONKU_P71_DIRECT_XYZ_RESEARCH=1
                SONKU_P72_NATIVE_XYZ_RT=1
                SONKU_P75_MUSIC_SAFE_RESEARCH=1
                SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1)
            add_test(NAME NativeSonKuP83RealtimeModeSourceAndMusicIntegrity
                COMMAND ARMixSonKuP83LiveSourceTests)
            juce_add_console_app(ARMixSonKuP83NativeTests
                PRODUCT_NAME "ArSonMix SonKu P83 Native JUCE v4 Tests")
            target_sources(ARMixSonKuP83NativeTests PRIVATE
                tests/sonku_p83_native_juce_v4_test.cpp)
            target_compile_features(ARMixSonKuP83NativeTests PRIVATE cxx_std_20)
            target_link_libraries(ARMixSonKuP83NativeTests PRIVATE
                juce::juce_audio_processors juce::juce_recommended_config_flags)
            target_compile_definitions(ARMixSonKuP83NativeTests PRIVATE
                ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                SONKU_P71_DIRECT_XYZ_RESEARCH=1
                SONKU_P72_NATIVE_XYZ_RT=1
                SONKU_P75_MUSIC_SAFE_RESEARCH=1
                SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1)
            add_test(NAME NativeSonKuP83JuceV4AudioAckLegacyRestoreAndHeadYaw
                COMMAND ARMixSonKuP83NativeTests)
            if(ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT)
              add_executable(ARMixSonKuP84LiveSourceTests
                  tests/sonku_p84_fused_single_core_test.cpp)
              target_compile_features(ARMixSonKuP84LiveSourceTests PRIVATE cxx_std_20)
              target_compile_definitions(ARMixSonKuP84LiveSourceTests PRIVATE
                  SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                  SONKU_P71_DIRECT_XYZ_RESEARCH=1
                  SONKU_P72_NATIVE_XYZ_RT=1
                  SONKU_P75_MUSIC_SAFE_RESEARCH=1
                  SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                  SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                  SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                  SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1)
              add_test(NAME NativeSonKuP84SingleCoreMusicFidelityAndWorldYaw
                  COMMAND ARMixSonKuP84LiveSourceTests)
              juce_add_console_app(ARMixSonKuP84NativeTests
                  PRODUCT_NAME "ArSonMix SonKu P84 Native JUCE v5 Tests")
              target_sources(ARMixSonKuP84NativeTests PRIVATE
                  tests/sonku_p84_native_juce_v5_test.cpp)
              target_compile_features(ARMixSonKuP84NativeTests PRIVATE cxx_std_20)
              target_link_libraries(ARMixSonKuP84NativeTests PRIVATE
                  juce::juce_audio_processors juce::juce_recommended_config_flags)
              target_compile_definitions(ARMixSonKuP84NativeTests PRIVATE
                  ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                  ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                  ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                  SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                  SONKU_P71_DIRECT_XYZ_RESEARCH=1
                  SONKU_P72_NATIVE_XYZ_RT=1
                  SONKU_P75_MUSIC_SAFE_RESEARCH=1
                  SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                  SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                  SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                  SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1)
              add_test(NAME NativeSonKuP84JuceV5AudioAckLegacySafeRestore
                  COMMAND ARMixSonKuP84NativeTests)
              if(ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT)
                add_executable(ARMixSonKuP85WorldSourceTests
                    tests/sonku_p85_world_locked_source_test.cpp)
                target_compile_features(ARMixSonKuP85WorldSourceTests PRIVATE cxx_std_20)
                target_compile_definitions(ARMixSonKuP85WorldSourceTests PRIVATE
                    SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                    SONKU_P71_DIRECT_XYZ_RESEARCH=1
                    SONKU_P72_NATIVE_XYZ_RT=1
                    SONKU_P75_MUSIC_SAFE_RESEARCH=1
                    SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                    SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                    SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                    SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                    SONKU_P85_WORLD_COHERENCE_RESEARCH=1)
                add_test(NAME NativeSonKuP85WorldCoherentMidYawSourceAndFidelity
                    COMMAND ARMixSonKuP85WorldSourceTests)
                juce_add_console_app(ARMixSonKuP85NativeTests
                    PRODUCT_NAME "ArSonMix SonKu P85 Native JUCE v6 Tests")
                target_sources(ARMixSonKuP85NativeTests PRIVATE
                    tests/sonku_p85_native_juce_v6_test.cpp)
                target_compile_features(ARMixSonKuP85NativeTests PRIVATE cxx_std_20)
                target_link_libraries(ARMixSonKuP85NativeTests PRIVATE
                    juce::juce_audio_processors juce::juce_recommended_config_flags)
                target_compile_definitions(ARMixSonKuP85NativeTests PRIVATE
                    ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                    ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                    ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                    ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                    SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                    SONKU_P71_DIRECT_XYZ_RESEARCH=1
                    SONKU_P72_NATIVE_XYZ_RT=1
                    SONKU_P75_MUSIC_SAFE_RESEARCH=1
                    SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                    SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                    SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                    SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                    SONKU_P85_WORLD_COHERENCE_RESEARCH=1)
                add_test(NAME NativeSonKuP85JuceV6AudioAckLegacySafeRestore
                    COMMAND ARMixSonKuP85NativeTests)
                if(ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT)
                  add_executable(ARMixSonKuP86FocusSourceTests
                      tests/sonku_p86_horizontal_focus_native_source_test.cpp)
                  target_compile_features(ARMixSonKuP86FocusSourceTests PRIVATE cxx_std_20)
                  target_compile_definitions(ARMixSonKuP86FocusSourceTests PRIVATE
                      SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                      SONKU_P71_DIRECT_XYZ_RESEARCH=1
                      SONKU_P72_NATIVE_XYZ_RT=1
                      SONKU_P75_MUSIC_SAFE_RESEARCH=1
                      SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                      SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                      SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                      SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                      SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                      SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1)
                  add_test(NAME NativeSonKuP86SixWallHorizontalFocusAndMusicIntegrity
                      COMMAND ARMixSonKuP86FocusSourceTests)
                  juce_add_console_app(ARMixSonKuP86NativeTests
                      PRODUCT_NAME "ArSonMix SonKu P86 Native JUCE v7 Tests")
                  target_sources(ARMixSonKuP86NativeTests PRIVATE
                      tests/sonku_p86_native_juce_v7_test.cpp)
                  target_compile_features(ARMixSonKuP86NativeTests PRIVATE cxx_std_20)
                  target_link_libraries(ARMixSonKuP86NativeTests PRIVATE
                      juce::juce_audio_processors juce::juce_recommended_config_flags)
                  target_compile_definitions(ARMixSonKuP86NativeTests PRIVATE
                      ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                      ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                      ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                      ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                      ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
                      SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                      SONKU_P71_DIRECT_XYZ_RESEARCH=1
                      SONKU_P72_NATIVE_XYZ_RT=1
                      SONKU_P75_MUSIC_SAFE_RESEARCH=1
                      SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                      SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                      SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                      SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                      SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                      SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1)
                  add_test(NAME NativeSonKuP86JuceV7AudioAckAndV6Restore
                      COMMAND ARMixSonKuP86NativeTests)
                  if(ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT)
                    add_executable(ARMixSonKuP87MusicSourceTests
                        tests/sonku_p87_musical_air_body_source_test.cpp)
                    target_compile_features(ARMixSonKuP87MusicSourceTests PRIVATE cxx_std_20)
                    target_compile_definitions(ARMixSonKuP87MusicSourceTests PRIVATE
                        SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                        SONKU_P71_DIRECT_XYZ_RESEARCH=1
                        SONKU_P72_NATIVE_XYZ_RT=1
                        SONKU_P75_MUSIC_SAFE_RESEARCH=1
                        SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                        SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                        SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                        SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                        SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                        SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                        SONKU_P87_MUSIC_BODY_RESEARCH=1)
                    add_test(NAME NativeSonKuP87MusicalAirBodyP86DryParityAndFdnBass
                        COMMAND ARMixSonKuP87MusicSourceTests)
                    juce_add_console_app(ARMixSonKuP87NativeTests
                        PRODUCT_NAME "ArSonMix SonKu P87 Native JUCE v8 Tests")
                    target_sources(ARMixSonKuP87NativeTests PRIVATE
                        tests/sonku_p87_native_juce_v8_test.cpp)
                    target_compile_features(ARMixSonKuP87NativeTests PRIVATE cxx_std_20)
                    target_link_libraries(ARMixSonKuP87NativeTests PRIVATE
                        juce::juce_audio_processors juce::juce_recommended_config_flags)
                    target_compile_definitions(ARMixSonKuP87NativeTests PRIVATE
                        ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                        ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                        ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                        ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                        ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
                        ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1
                        SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                        SONKU_P71_DIRECT_XYZ_RESEARCH=1
                        SONKU_P72_NATIVE_XYZ_RT=1
                        SONKU_P75_MUSIC_SAFE_RESEARCH=1
                        SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                        SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                        SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                        SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                        SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                        SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                        SONKU_P87_MUSIC_BODY_RESEARCH=1)
                    add_test(NAME NativeSonKuP87JuceV8AudioAppliedAckV7Restore
                        COMMAND ARMixSonKuP87NativeTests)
                    if(ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT)
                      add_executable(ARMixSonKuP88SourceTests
                          tests/sonku_p88_height_distance_source_test.cpp)
                      target_compile_features(ARMixSonKuP88SourceTests PRIVATE cxx_std_20)
                      target_compile_definitions(ARMixSonKuP88SourceTests PRIVATE
                          SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                          SONKU_P71_DIRECT_XYZ_RESEARCH=1
                          SONKU_P72_NATIVE_XYZ_RT=1
                          SONKU_P75_MUSIC_SAFE_RESEARCH=1
                          SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                          SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                          SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                          SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                          SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                          SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                          SONKU_P87_MUSIC_BODY_RESEARCH=1
                          SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1)
                      add_test(NAME NativeSonKuP88MeasuredEarHeightAndDistanceDrr
                          COMMAND ARMixSonKuP88SourceTests)
                      juce_add_console_app(ARMixSonKuP88NativeTests
                          PRODUCT_NAME "ArSonMix SonKu P88 JUCE v9 State Tests")
                      target_sources(ARMixSonKuP88NativeTests PRIVATE
                          tests/sonku_p88_native_juce_v9_test.cpp)
                      target_compile_features(ARMixSonKuP88NativeTests PRIVATE cxx_std_20)
                      target_link_libraries(ARMixSonKuP88NativeTests PRIVATE
                          juce::juce_audio_processors juce::juce_recommended_config_flags)
                      target_compile_definitions(ARMixSonKuP88NativeTests PRIVATE
                          ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1
                          ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT=1
                          SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                          SONKU_P71_DIRECT_XYZ_RESEARCH=1
                          SONKU_P72_NATIVE_XYZ_RT=1
                          SONKU_P75_MUSIC_SAFE_RESEARCH=1
                          SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                          SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                          SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                          SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                          SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                          SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                          SONKU_P87_MUSIC_BODY_RESEARCH=1
                          SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1)
                      add_test(NAME NativeSonKuP88JuceV9AppliedAckAndV8Restore
                          COMMAND ARMixSonKuP88NativeTests)
                      if(ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT)
                        add_executable(ARMixSonKuP89SourceTests
                            tests/sonku_p89_stereo_room_depth_source_test.cpp)
                        target_compile_features(ARMixSonKuP89SourceTests PRIVATE cxx_std_20)
                        target_compile_definitions(ARMixSonKuP89SourceTests PRIVATE
                            SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                            SONKU_P71_DIRECT_XYZ_RESEARCH=1
                            SONKU_P72_NATIVE_XYZ_RT=1
                            SONKU_P75_MUSIC_SAFE_RESEARCH=1
                            SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                            SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                            SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                            SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                            SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                            SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                            SONKU_P87_MUSIC_BODY_RESEARCH=1
                            SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
                            SONKU_P89_DEPTH_COHERENCE_RESEARCH=1)
                        add_test(NAME NativeSonKuP89RoomAnchoredStereoAndP88GoldenParity
                            COMMAND ARMixSonKuP89SourceTests)
                        juce_add_console_app(ARMixSonKuP89NativeTests
                            PRODUCT_NAME "ArSonMix SonKu P89 JUCE v10 State Tests")
                        target_sources(ARMixSonKuP89NativeTests PRIVATE
                            tests/sonku_p89_native_juce_v10_test.cpp)
                        target_compile_features(ARMixSonKuP89NativeTests PRIVATE cxx_std_20)
                        target_link_libraries(ARMixSonKuP89NativeTests PRIVATE
                            juce::juce_audio_processors juce::juce_recommended_config_flags)
                        target_compile_definitions(ARMixSonKuP89NativeTests PRIVATE
                            ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT=1
                            ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT=1
                            SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                            SONKU_P71_DIRECT_XYZ_RESEARCH=1
                            SONKU_P72_NATIVE_XYZ_RT=1
                            SONKU_P75_MUSIC_SAFE_RESEARCH=1
                            SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                            SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                            SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                            SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                            SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                            SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                            SONKU_P87_MUSIC_BODY_RESEARCH=1
                            SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
                            SONKU_P89_DEPTH_COHERENCE_RESEARCH=1)
                        add_test(NAME NativeSonKuP89JuceV10AppliedAckAndV9Restore
                            COMMAND ARMixSonKuP89NativeTests)
                        if(ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT)
                          add_executable(ARMixSonKuP90SourceTests
                              tests/sonku_p90_true_external_source_test.cpp)
                          target_compile_features(ARMixSonKuP90SourceTests PRIVATE cxx_std_20)
                          target_compile_definitions(ARMixSonKuP90SourceTests PRIVATE
                              SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                              SONKU_P71_DIRECT_XYZ_RESEARCH=1
                              SONKU_P72_NATIVE_XYZ_RT=1
                              SONKU_P75_MUSIC_SAFE_RESEARCH=1
                              SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                              SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                              SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                              SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                              SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                              SONKU_P87_MUSIC_BODY_RESEARCH=1
                              SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
                              SONKU_P89_DEPTH_COHERENCE_RESEARCH=1
                              SONKU_P90_TRUE_EXTERNAL_RESEARCH=1)
                          add_test(NAME NativeSonKuP90StereoExternalizationSource
                              COMMAND ARMixSonKuP90SourceTests)
                          add_executable(ARMixSonKuP91P92MusicBassTests
                              tests/sonku_p91_p92_music_bass_foundation_test.cpp)
                          target_compile_features(ARMixSonKuP91P92MusicBassTests PRIVATE cxx_std_20)
                          target_compile_definitions(ARMixSonKuP91P92MusicBassTests PRIVATE
                              SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                              SONKU_P71_DIRECT_XYZ_RESEARCH=1
                              SONKU_P72_NATIVE_XYZ_RT=1
                              SONKU_P75_MUSIC_SAFE_RESEARCH=1
                              SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                              SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                              SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                              SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                              SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                              SONKU_P87_MUSIC_BODY_RESEARCH=1
                              SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
                              SONKU_P89_DEPTH_COHERENCE_RESEARCH=1
                              SONKU_P90_TRUE_EXTERNAL_RESEARCH=1)
                          add_test(NAME NativeSonKuP91P92MusicFidelityWorldBassAndRoom
                              COMMAND ARMixSonKuP91P92MusicBassTests)
                          if(ARMIX_SONKU_EXPERIMENTAL_P94_FRONT_BACK_DEPTH)
                            add_executable(ARMixSonKuP94ReferenceTests
                                tests/sonku_p94_front_back_depth_source_test.cpp)
                            target_compile_features(ARMixSonKuP94ReferenceTests PRIVATE cxx_std_20)
                            target_compile_definitions(ARMixSonKuP94ReferenceTests PRIVATE
                                $<TARGET_PROPERTY:ARMixSonKuP91P92MusicBassTests,COMPILE_DEFINITIONS>)
                            add_executable(ARMixSonKuP94SourceTests
                                tests/sonku_p94_front_back_depth_source_test.cpp)
                            target_compile_features(ARMixSonKuP94SourceTests PRIVATE cxx_std_20)
                            # Reuse the proven exact P9.1/P9.2 native flag set.
                            # Do not duplicate a parallel DSP/test configuration.
                            target_compile_definitions(ARMixSonKuP94SourceTests PRIVATE
                                $<TARGET_PROPERTY:ARMixSonKuP91P92MusicBassTests,COMPILE_DEFINITIONS>
                                SONKU_P94_FRONT_BACK_DEPTH_RESEARCH=1)
                            add_test(NAME NativeSonKuP94FrontBackDepthA_BSource
                                COMMAND ARMixSonKuP94SourceTests)
                            add_test(NAME NativeSonKuP94LevelMatchedAB
                                COMMAND "${Python3_EXECUTABLE}"
                                    "${CMAKE_SOURCE_DIR}/scripts/verify_sonku_p94_acoustic_levels.py"
                                    "$<TARGET_FILE:ARMixSonKuP94ReferenceTests>"
                                    "$<TARGET_FILE:ARMixSonKuP94SourceTests>")
                          endif()
                          if(ARMIX_SONKU_EXPERIMENTAL_P95_MUSICAL_PRESENCE)
                            add_executable(ARMixSonKuP95MusicTests
                                tests/sonku_p95_musical_presence_source_test.cpp)
                            target_compile_features(ARMixSonKuP95MusicTests PRIVATE cxx_std_20)
                            target_compile_definitions(ARMixSonKuP95MusicTests PRIVATE
                                $<TARGET_PROPERTY:ARMixSonKuP91P92MusicBassTests,COMPILE_DEFINITIONS>
                                SONKU_P94_FRONT_BACK_DEPTH_RESEARCH=1
                                SONKU_P95_MUSICAL_PRESENCE_RESEARCH=1
                                $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT}>:SONKU_P96_DISTANCE_REINFORCEMENT_RESEARCH=1>
                                $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT}>:SONKU_P97_STAGE_IMPACT_RESEARCH=1>
                                $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING}>:SONKU_P98_SCENE_VOICING_RESEARCH=1>
                                $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH}>:SONKU_P99_MUSICAL_VOCAL_DEPTH_RESEARCH=1>)
                            add_test(NAME NativeSonKuP95MusicPresenceVenue
                                COMMAND ARMixSonKuP95MusicTests)
                          endif()
                          if(ARMIX_SONKU_EXPERIMENTAL_P96_DISTANCE_REINFORCEMENT)
                            add_executable(ARMixSonKuP96DistanceTests
                                tests/sonku_p96_distance_reinforcement_source_test.cpp)
                            target_compile_features(ARMixSonKuP96DistanceTests PRIVATE cxx_std_20)
                            add_test(NAME NativeSonKuP96DistanceBassAndTrebleRetention
                                COMMAND ARMixSonKuP96DistanceTests)
                          endif()
                          if(ARMIX_SONKU_EXPERIMENTAL_P97_STAGE_IMPACT)
                            add_executable(ARMixSonKuP97StageTests
                                tests/sonku_p97_stage_impact_source_test.cpp)
                            target_compile_features(ARMixSonKuP97StageTests PRIVATE cxx_std_20)
                            add_test(NAME NativeSonKuP97BassVocalExternalAirSafety
                                COMMAND ARMixSonKuP97StageTests)
                          endif()
                          if(ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING)
                            add_executable(ARMixSonKuP98VoicingTests
                                tests/sonku_p98_scene_voicing_source_test.cpp)
                            target_compile_features(ARMixSonKuP98VoicingTests PRIVATE cxx_std_20)
                            add_test(NAME NativeSonKuP98SceneVoicingVenueLock
                                COMMAND ARMixSonKuP98VoicingTests)
                          endif()
                          if(ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH)
                            add_executable(ARMixSonKuP99VocalDepthTests
                                tests/sonku_p99_vocal_depth_source_test.cpp)
                            target_compile_features(ARMixSonKuP99VocalDepthTests PRIVATE cxx_std_20)
                            add_test(NAME NativeSonKuP99AdaptiveVocalDepthVenueLock
                                COMMAND ARMixSonKuP99VocalDepthTests)
                            add_executable(ARMixSonKuP99DefaultOrbitTests
                                tests/sonku_p99_default_orbit_source_test.cpp)
                            target_compile_features(ARMixSonKuP99DefaultOrbitTests PRIVATE cxx_std_20)
                            # Exactly the same nested P9 physical/native core
                            # flags as its P95/P96/P97/P98/P99 integrated build.
                            target_compile_definitions(ARMixSonKuP99DefaultOrbitTests PRIVATE
                                $<TARGET_PROPERTY:ARMixSonKuP95MusicTests,COMPILE_DEFINITIONS>)
                            add_test(NAME NativeSonKuP99NewDefaultOrbitNative
                                COMMAND ARMixSonKuP99DefaultOrbitTests)
                          endif()
                          juce_add_console_app(ARMixSonKuP90NativeTests
                              PRODUCT_NAME "ArSonMix SonKu P90 JUCE v11 State Tests")
                          target_sources(ARMixSonKuP90NativeTests PRIVATE
                              tests/sonku_p90_native_juce_v11_test.cpp)
                          target_compile_features(ARMixSonKuP90NativeTests PRIVATE cxx_std_20)
                          target_link_libraries(ARMixSonKuP90NativeTests PRIVATE
                              juce::juce_audio_processors juce::juce_recommended_config_flags)
                          target_compile_definitions(ARMixSonKuP90NativeTests PRIVATE
                              ARMIX_SONKU_EXPERIMENTAL_NATIVE_XYZ_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P83_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P84_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P85_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P86_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P87_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P88_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P89_NATIVE_RT=1
                              ARMIX_SONKU_EXPERIMENTAL_P90_NATIVE_RT=1
                              $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING}>:ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING=1>
                              $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P98_SCENE_VOICING}>:SONKU_P98_SCENE_VOICING_RESEARCH=1>
                              $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH}>:SONKU_P99_MUSICAL_VOCAL_DEPTH_RESEARCH=1>
                              $<$<BOOL:${ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH}>:ARMIX_SONKU_EXPERIMENTAL_P99_VOCAL_DEPTH=1>
                              SONKU_P7_MEASURED_ELEVATION_RESEARCH=1
                              SONKU_P71_DIRECT_XYZ_RESEARCH=1
                              SONKU_P72_NATIVE_XYZ_RT=1
                              SONKU_P75_MUSIC_SAFE_RESEARCH=1
                              SONKU_P80_TRANSPARENT_BASS_RESEARCH=1
                              SONKU_P82_MULTIBAND_ROOM_RESEARCH=1
                              SONKU_P83_PHYSICAL_SPEAKER_RESEARCH=1
                              SONKU_P84_SINGLE_CORE_FUSION_RESEARCH=1
                              SONKU_P85_WORLD_COHERENCE_RESEARCH=1
                              SONKU_P86_HORIZONTAL_FOCUS_RESEARCH=1
                              SONKU_P87_MUSIC_BODY_RESEARCH=1
                              SONKU_P88_PERCEPTUAL_ALIGNMENT_RESEARCH=1
                              SONKU_P89_DEPTH_COHERENCE_RESEARCH=1
                              SONKU_P90_TRUE_EXTERNAL_RESEARCH=1)
                          add_test(NAME NativeSonKuP90JuceV11AppliedAckAndLegacyRestore
                              COMMAND ARMixSonKuP90NativeTests)
                        endif()
                      endif()
                    endif()
                  endif()
                endif()
              endif()
            endif()
          endif()
        endif()
      endif()
    endif()
  endif()
  # Pure control-plane first-run routing selection: no JUCE, drivers,
  # WASAPI activation or callback dependencies. Full Windows CTest gate.
  add_executable(ARMixFirstRunEndpointPolicyTests
      tests/first_run_endpoint_policy_test.cpp
      engine/device/FirstRunEndpointPolicy.h)
  target_compile_features(ARMixFirstRunEndpointPolicyTests PRIVATE cxx_std_20)
  add_test(NAME NativeFirstRunVBCAblePhysicalOutputIdentityAndASIOPreservation
      COMMAND ARMixFirstRunEndpointPolicyTests)
  if(WIN32)
    add_executable(ARMixWindowsFirstRunReadOnlyTests
        tests/windows_first_run_endpoint_discovery_test.cpp
        engine/device/WindowsFirstRunEndpointDiscovery.h
        engine/device/WindowsAudioPropertyKeys.cpp)
    target_compile_features(ARMixWindowsFirstRunReadOnlyTests PRIVATE cxx_std_20)
    target_link_libraries(ARMixWindowsFirstRunReadOnlyTests PRIVATE ole32 uuid)
    add_test(NAME NativeWindowsFirstRunReadOnlyMMDeviceIdentityNoGuess
        COMMAND ARMixWindowsFirstRunReadOnlyTests)
  endif()
  add_executable(ARMixFxStructuralHandoffTests tests/live_fx_structural_handoff_test.cpp)
  target_compile_features(ARMixFxStructuralHandoffTests PRIVATE cxx_std_20)
  add_test(NAME R0BStructuralFxAckAndControlThreadRetirement COMMAND ARMixFxStructuralHandoffTests)
  add_executable(ARMixHarmonyOfflineAb tools/harmony_offline_ab.cpp)
  target_compile_features(ARMixHarmonyOfflineAb PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyOfflineDryAndABRenderHarness COMMAND ARMixHarmonyOfflineAb --self-test)
  add_executable(ARMixHarmonyPitchSyncTests tests/harmony_pitch_synchronous_test.cpp)
  target_compile_features(ARMixHarmonyPitchSyncTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyPitchSynchronousFormantCandidateAndBlockParity COMMAND ARMixHarmonyPitchSyncTests)
  add_executable(ARMixHarmonySpatialTests tests/harmony_stage_spatial_test.cpp)
  target_compile_features(ARMixHarmonySpatialTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyBackingStageSpatialDepthAndMonoPDC COMMAND ARMixHarmonySpatialTests)
  add_executable(ARMixHarmonyDspTests tests/harmony_dsp_test.cpp)
  target_compile_features(ARMixHarmonyDspTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyMultivoicePitchAndRealtimeFinitePCM COMMAND ARMixHarmonyDspTests)
  # Non-gating synthetic engine-only CPU profile (not ASIO certification).
  add_executable(ARMixHarmonyCpuProfileTests tests/harmony_cpu_profile_test.cpp)
  target_compile_features(ARMixHarmonyCpuProfileTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonySyntheticCallbackCpuProfile COMMAND ARMixHarmonyCpuProfileTests)
  add_executable(ARMixHarmonyMusicGuideTests tests/harmony_music_key_test.cpp)
  target_compile_features(ARMixHarmonyMusicGuideTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyCrossChannelMusicKeyAndManualFallback COMMAND ARMixHarmonyMusicGuideTests)
  juce_add_console_app(ARMixHarmonyChannelPcmTests PRODUCT_NAME "ArSonMix Native Harmony Music Channel PCM")
  target_sources(ARMixHarmonyChannelPcmTests PRIVATE tests/harmony_music_bank_test.cpp)
  target_link_libraries(ARMixHarmonyChannelPcmTests PRIVATE juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixHarmonyChannelPcmTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyMusicFromOtherChannelIdAndStateMigration COMMAND ARMixHarmonyChannelPcmTests)
  # Explicit FX lease + ChannelId PCM regression: continuous Harmony DSP on
  # disabled insert/rack, exact dry PDC and state-identical wet reactivation.
  juce_add_console_app(ARMixHarmonyBypassPcmTests PRODUCT_NAME "ArSonMix Harmony Clickless Bypass PCM")
  target_sources(ARMixHarmonyBypassPcmTests PRIVATE tests/harmony_bypass_reliability_test.cpp)
  target_link_libraries(ARMixHarmonyBypassPcmTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixHarmonyBypassPcmTests PRIVATE cxx_std_20)
  add_test(NAME NativeHarmonyWarmBypassRackSlotAndLatencyParity COMMAND ARMixHarmonyBypassPcmTests)
  add_test(NAME ApprovedNativeHarmonyEditorAckAndSingleGui COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/native_harmony_assembly_test.py")
  # AN-01 research-only foundation. Compile and test, never register a live FX.
  add_executable(ARMixAntiNoizCoreTests tests/anti_noiz_core_test.cpp)
  target_compile_features(ARMixAntiNoizCoreTests PRIVATE cxx_std_20)
  add_test(NAME AntiNoizAN01StandaloneResearchCorePCM COMMAND ARMixAntiNoizCoreTests)
  add_executable(ARMixAntiNoizControlTests tests/anti_noiz_control_test.cpp)
  target_compile_features(ARMixAntiNoizControlTests PRIVATE cxx_std_20)
  add_test(NAME AntiNoizStandaloneResearchControl COMMAND ARMixAntiNoizControlTests)
  add_executable(ARMixMixerRoutingTests tests/mixer_routing_plan_test.cpp)
  target_compile_features(ARMixMixerRoutingTests PRIVATE cxx_std_20)
  add_dependencies(ARMixMixerRoutingTests ARMixAntiNoizCoreTests ARMixAntiNoizControlTests)
  add_dependencies(ARMixMixerRoutingTests ARMixHarmonyDspTests ARMixHarmonyMusicGuideTests ARMixHarmonyChannelPcmTests ARMixHarmonyBypassPcmTests ARMixHarmonyCpuProfileTests)
  add_test(NAME TenStripStaticRoutingAndMaster COMMAND ARMixMixerRoutingTests)
  # M3D atomic native Session: the accepted Console roster cannot advance
  # without a successful epoch/revision-gated PCM publication.
  add_executable(ARMixDynamicAcceptedSessionTests tests/dynamic_accepted_session_test.cpp)
  target_compile_features(ARMixDynamicAcceptedSessionTests PRIVATE cxx_std_20)
  add_test(NAME M3DAtomicStudioBusFxChannelSessionRollback COMMAND ARMixDynamicAcceptedSessionTests)
  # ArSon Player M0: virtual stereo PCM source + trusted-MAIN first-sound
  # planner + SOURCE ONLY and shared-deck fan-out, with zero RT allocations.
  add_executable(ARMixPlayerVirtualSourceTests tests/player_virtual_source_pcm_test.cpp)
  target_compile_features(ARMixPlayerVirtualSourceTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerVirtualPcmFirstSoundAndSourceOnly COMMAND ARMixPlayerVirtualSourceTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPlayerVirtualSourceTests)
  find_package(Threads REQUIRED)
  add_executable(ARMixPlayerPcmRingTests tests/player_pcm_ring_test.cpp)
  target_compile_features(ARMixPlayerPcmRingTests PRIVATE cxx_std_20)
  target_link_libraries(ARMixPlayerPcmRingTests PRIVATE Threads::Threads)
  add_test(NAME ArSonPlayerWorkerToRealtimeStereoRing COMMAND ARMixPlayerPcmRingTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPlayerPcmRingTests)
  # M1/M2 portable show editor + progressive wave index: actual native
  # executables, no mock browser or hardware runner needed.
  add_executable(ARMixPlayerShowEditTests tests/player_show_edit_policy_test.cpp)
  target_compile_features(ARMixPlayerShowEditTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerM1StableSetlistCurrentAndQueueIndexes
      COMMAND ARMixPlayerShowEditTests)
  add_executable(ARMixPlayerWaveformTests tests/player_waveform_index_test.cpp)
  target_compile_features(ARMixPlayerWaveformTests PRIVATE cxx_std_20)
  target_link_libraries(ARMixPlayerWaveformTests PRIVATE Threads::Threads)
  add_test(NAME ArSonPlayerM2ProgressiveRealtimeSafeWaveform
      COMMAND ARMixPlayerWaveformTests)
  add_executable(ARMixPlayerCrossfadeTests tests/player_crossfade_curve_test.cpp)
  target_compile_features(ARMixPlayerCrossfadeTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerM3FiniteEqualPowerCrossfade
      COMMAND ARMixPlayerCrossfadeTests)
  add_executable(ARMixPlayerShowTransitionTests
      tests/player_show_transition_policy_test.cpp)
  target_compile_features(ARMixPlayerShowTransitionTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerM3TransactionalQueueAndAutoNextDeadline
      COMMAND ARMixPlayerShowTransitionTests)
  add_dependencies(ARMixMixerRoutingTests
      ARMixPlayerShowEditTests ARMixPlayerWaveformTests
      ARMixPlayerCrossfadeTests ARMixPlayerShowTransitionTests)
  # MV-N14: isolated archive codec regression, no extra CI workflow,
  # playback owner, audio callback or device requirement.
  juce_add_console_app(ARMixPlayerSetlistArchiveTests
      PRODUCT_NAME "ArSonMix Player Setlist Archive Contract")
  target_sources(ARMixPlayerSetlistArchiveTests PRIVATE
      tests/player_setlist_archive_test.cpp)
  target_link_libraries(ARMixPlayerSetlistArchiveTests PRIVATE
      juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixPlayerSetlistArchiveTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerV1V2V3SetlistArchiveMigrationAndPersistence
      COMMAND ARMixPlayerSetlistArchiveTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPlayerSetlistArchiveTests)
  juce_add_console_app(ARMixPlayerDecodeTests PRODUCT_NAME "ArSon Player Native Decoder Integration")
  target_sources(ARMixPlayerDecodeTests PRIVATE tests/player_native_decode_test.cpp)
  target_link_libraries(ARMixPlayerDecodeTests PRIVATE
      juce::juce_audio_formats juce::juce_recommended_config_flags)
  target_compile_features(ARMixPlayerDecodeTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerRealWavDecodeResampleAndTransport COMMAND ARMixPlayerDecodeTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPlayerDecodeTests)
  # M2: independent stereo key/tempo, documented MIT-vendored Signalsmith.
  # Build under the existing Windows mixer test target; no new CI lane.
  add_executable(ARMixPlayerPitchTempoTests tests/player_pitch_tempo_test.cpp)
  target_include_directories(ARMixPlayerPitchTempoTests PRIVATE
      "${CMAKE_CURRENT_SOURCE_DIR}/third_party/signalsmith")
  target_compile_features(ARMixPlayerPitchTempoTests PRIVATE cxx_std_20)
  add_test(NAME ArSonPlayerM2IndependentKeyTempoStereoPCM
      COMMAND ARMixPlayerPitchTempoTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPlayerPitchTempoTests)
  # KeyControl candidate: standalone real PCM/RT evidence, not picker admission.
  add_executable(ARMixKeyControlCoreTests tests/key_control_core_test.cpp)
  target_compile_features(ARMixKeyControlCoreTests PRIVATE cxx_std_20)
  add_test(NAME KeyControlCandidateFixedLatencyStereoPCM COMMAND ARMixKeyControlCoreTests)
  add_dependencies(ARMixMixerRoutingTests ARMixKeyControlCoreTests)
  # Windows release workflow builds ARMixMixerRoutingTests explicitly, then runs
  # all CTests. Make its native session regression a build dependency so the
  # new executable is actually present (without editing the CI target list).
  add_dependencies(ARMixMixerRoutingTests ARMixDynamicAcceptedSessionTests)
  # O1/O2: integrated deterministic PCM on the existing Windows FAT CTest.
  # No additional workflow job or duplicate native build.
  add_executable(ARMixPhysicalExternalOutputTests tests/physical_external_output_pcm_test.cpp)
  target_compile_features(ARMixPhysicalExternalOutputTests PRIVATE cxx_std_20)
  add_test(NAME O1PhysicalExternalOutputNativePcmAndFailClosedRouting
           COMMAND ARMixPhysicalExternalOutputTests)
  add_dependencies(ARMixMixerRoutingTests ARMixPhysicalExternalOutputTests)
  # Integration-only producer/consumer: accepted ChannelId readback + real
  # offline PCM with CH07/CH02, GROUP, wet FX RETURN and MONITOR. No new host.
  add_executable(ARMixConsoleBridgeV6Tests tests/console_native_integration_test.cpp
      integration/ConsoleNativeContractV6.h)
  target_compile_features(ARMixConsoleBridgeV6Tests PRIVATE cxx_std_20)
  add_test(NAME ConsoleV6NativeAcceptedSnapshotAndGoldenPCM COMMAND ARMixConsoleBridgeV6Tests)
  # Existing Windows build target pulls in this test without a second workflow.
  add_dependencies(ARMixMixerRoutingTests ARMixConsoleBridgeV6Tests)
  # M3-B INTEGRATOR-only readback serialization of real ChannelId PCM.
  # Never installs a second callback, renderer or fake live source.
  juce_add_console_app(ARMixNativeV8ProjectionTests PRODUCT_NAME "ArSonMix Native V8 Readback Projection Tests")
  target_sources(ARMixNativeV8ProjectionTests PRIVATE tests/approved_native_v8_projection_test.cpp integration/ApprovedNativeV8Projection.h integration/ApprovedNativeControlIntent.h integration/ApprovedNativeRuntimeSnapshot.h)
  target_link_libraries(ARMixNativeV8ProjectionTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixNativeV8ProjectionTests PRIVATE cxx_std_20)
  add_test(NAME M3BNativeV8StableIdReadbackAndFailClosedProjection COMMAND ARMixNativeV8ProjectionTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeV8ProjectionTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeFxExtensionTests)
  juce_add_console_app(ARMixApprovedRoutingPcmTests PRODUCT_NAME "ArSonMix Approved WIRE PCM Tests")
  target_sources(ARMixApprovedRoutingPcmTests PRIVATE tests/approved_native_routing_pcm_test.cpp)
  target_link_libraries(ARMixApprovedRoutingPcmTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixApprovedRoutingPcmTests PRIVATE cxx_std_20)
  add_test(NAME P0ApprovedDecoderChannelToChannelAndSourceOnlyPCM COMMAND ARMixApprovedRoutingPcmTests)
  # M3a: actual ChannelId vs M4 production blocks before compatibility retirement.
  add_executable(ARMixProductionRenderAuditTests tests/production_render_audit_test.cpp)
  target_compile_features(ARMixProductionRenderAuditTests PRIVATE cxx_std_20)
  add_test(NAME M3ActualProductionRenderPathAndFailSilentCounters COMMAND ARMixProductionRenderAuditTests)
  add_dependencies(ARMixMixerRoutingTests ARMixApprovedRoutingPcmTests)
  add_executable(ARMixPhysicalLoopbackTests tests/physical_loopback_test.cpp)
  add_test(NAME physical_loopback_cpp COMMAND ARMixPhysicalLoopbackTests)

  add_executable(ARMixLatencyCompensationTests tests/dynamic_latency_compensation_test.cpp)
  target_compile_features(ARMixLatencyCompensationTests PRIVATE cxx_std_20)
  add_test(NAME NativeGraphLatencyAlignedFanInAndHardwarePCM COMMAND ARMixLatencyCompensationTests)
  add_dependencies(ARMixMixerRoutingTests ARMixLatencyCompensationTests)
  add_executable(ARMixChannelRoutingContractTests tests/channel_routing_contract_test.cpp)
  target_compile_features(ARMixChannelRoutingContractTests PRIVATE cxx_std_20)
  add_test(NAME MonoStereoSparsePhysicalPortRouting COMMAND ARMixChannelRoutingContractTests)
  add_executable(ARMixChannelSendTests tests/channel_send_plan_test.cpp)
  target_compile_features(ARMixChannelSendTests PRIVATE cxx_std_20)
  add_test(NAME TenChannelAcyclicPrePostSends COMMAND ARMixChannelSendTests)
  add_executable(ARMixPreparedMixerBlockTests tests/prepared_mixer_block_test.cpp)
  target_compile_features(ARMixPreparedMixerBlockTests PRIVATE cxx_std_20)
  add_test(NAME TenChannelEndToEndPreparedAudioRender COMMAND ARMixPreparedMixerBlockTests)
  juce_add_console_app(ARMixJucePortMaskTests PRODUCT_NAME "ArSonMix JUCE Port Mask Snapshot Tests")
  target_sources(ARMixJucePortMaskTests PRIVATE tests/juce_active_port_snapshot_test.cpp engine/device/JuceActivePortSnapshot.h)
  target_link_libraries(ARMixJucePortMaskTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags)
  target_compile_features(ARMixJucePortMaskTests PRIVATE cxx_std_20)
  add_test(NAME JuceSparseActiveChannelMaskAndEpoch COMMAND ARMixJucePortMaskTests)
  juce_add_console_app(ARMixNativeMixerSessionTests PRODUCT_NAME "ArSonMix Bound Native Routing Tests")
  target_sources(ARMixNativeMixerSessionTests PRIVATE tests/prepared_native_mixer_session_test.cpp engine/core/PreparedNativeMixerSession.h)
  target_link_libraries(ARMixNativeMixerSessionTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags)
  target_compile_features(ARMixNativeMixerSessionTests PRIVATE cxx_std_20)
  add_test(NAME P1FPhysicalPortToNativeMasterAndEpochGuard COMMAND ARMixNativeMixerSessionTests)
  add_executable(ARMixTenChannelLiveControlTests tests/realtime_ten_channel_controls_test.cpp)
  target_compile_features(ARMixTenChannelLiveControlTests PRIVATE cxx_std_20)
  add_test(NAME P1ITenChannelLiveFaderPanMuteSoloAndStableFx COMMAND ARMixTenChannelLiveControlTests)
  add_executable(ARMixDedicatedAuxBusTests tests/dedicated_aux_bus_test.cpp)
  target_compile_features(ARMixDedicatedAuxBusTests PRIVATE cxx_std_20)
  add_test(NAME P1KTenIndependentInputsAndFourDedicatedAuxReturns COMMAND ARMixDedicatedAuxBusTests)
  juce_add_console_app(ARMixLiveChannelFxTests PRODUCT_NAME "ArSonMix P1H Independent Channel FX Tests")
  target_sources(ARMixLiveChannelFxTests PRIVATE tests/live_channel_fx_graph_test.cpp engine/core/LiveChannelFxGraph.h)
  target_link_libraries(ARMixLiveChannelFxTests PRIVATE juce::juce_audio_processors juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixLiveChannelFxTests PRIVATE cxx_std_20)
  add_test(NAME P1HRealNativePerChannelFxAndSafeRetirement COMMAND ARMixLiveChannelFxTests)
  juce_add_console_app(ARMixNativeDrySendTests PRODUCT_NAME "ArSonMix Live Dry Send and BUS Tests")
  target_sources(ARMixNativeDrySendTests PRIVATE tests/native_dry_route_command_test.cpp engine/core/NativeDryRouteCommand.h)
  target_link_libraries(ARMixNativeDrySendTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixNativeDrySendTests PRIVATE cxx_std_20)
  add_test(NAME LiveNativePrePostSendAndBusContract COMMAND ARMixNativeDrySendTests)
  # Device reopen must not silently replace an authored ChannelId mixer.
  add_executable(ARMixDeviceSessionTransitionTests tests/device_session_transition_policy_test.cpp engine/device/DeviceSessionTransitionPolicy.h)
  target_compile_features(ARMixDeviceSessionTransitionTests PRIVATE cxx_std_20)
  add_test(NAME NonDestructiveAudioSetupRetainsMixerDocument COMMAND ARMixDeviceSessionTransitionTests)
  # M2 control-thread device Apply owner: UI preflight, exact pin identity,
  # nested modal reentry, accepted readback and fail-closed rollback.
  juce_add_console_app(ARMixDeviceApplyCoordinatorTests PRODUCT_NAME "ArSonMix Device Apply Coordinator Tests")
  target_sources(ARMixDeviceApplyCoordinatorTests PRIVATE
      tests/native_device_apply_coordinator_test.cpp src/NativeDeviceApplyCoordinator.h)
  target_link_libraries(ARMixDeviceApplyCoordinatorTests PRIVATE
      juce::juce_audio_devices juce::juce_recommended_config_flags)
  target_compile_features(ARMixDeviceApplyCoordinatorTests PRIVATE cxx_std_20)
  add_test(NAME NativeDeviceApplyPinValidationAndRollbackEvidence COMMAND ARMixDeviceApplyCoordinatorTests)
  juce_add_console_app(ARMixVst3StartupSafetyTests PRODUCT_NAME "ArSonMix Waves VST3 Identity and Recovery Tests")
  target_sources(ARMixVst3StartupSafetyTests PRIVATE
      tests/vst3_waves_identity_startup_test.cpp
      src/Vst3DescriptionCache.h src/Vst3ScanIsolation.h src/StartupVst3RecoveryGuard.h)
  target_link_libraries(ARMixVst3StartupSafetyTests PRIVATE
      juce::juce_audio_processors juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixVst3StartupSafetyTests PRIVATE cxx_std_20)
  add_test(NAME WavesVst3IdentityAndStartupCrashRecovery COMMAND ARMixVst3StartupSafetyTests $<TARGET_FILE:ARMixConsole>)
  juce_add_console_app(ARMixRuntimeVendorJournalTests PRODUCT_NAME "ArSonMix Runtime Vendor Recovery Tests")
  target_sources(ARMixRuntimeVendorJournalTests PRIVATE tests/runtime_vendor_crash_journal_test.cpp
      src/RuntimeVendorCrashJournal.h)
  target_link_libraries(ARMixRuntimeVendorJournalTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixRuntimeVendorJournalTests PRIVATE cxx_std_20)
  add_test(NAME RuntimeVendorCrashJournalAndSafeRecovery COMMAND ARMixRuntimeVendorJournalTests)
  add_test(NAME Vst3WaveShellHostContextOrderingFixture
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_waveshell_juce_patch.py")
  add_executable(ARMixLiveRoutingEpochTests tests/live_port_epoch_publisher_test.cpp)
  target_compile_features(ARMixLiveRoutingEpochTests PRIVATE cxx_std_20)
  add_test(NAME P1ELivePortGenerationRevisionAndRealtimeRetirement COMMAND ARMixLiveRoutingEpochTests)
  add_executable(ARMixOrbitPhaseTests tests/orbit_phase_test.cpp)
  target_compile_features(ARMixOrbitPhaseTests PRIVATE cxx_std_20)
  add_test(NAME VstAzimuthOrbitRamp COMMAND ARMixOrbitPhaseTests)
  add_executable(ARMixOrbitMotionTests tests/orbit_motion_test.cpp)
  target_compile_features(ARMixOrbitMotionTests PRIVATE cxx_std_20)
  add_test(NAME VstThreeAxisMotionPaths COMMAND ARMixOrbitMotionTests)
  add_executable(ARMixOrbitDistanceTests tests/orbit_distance_mapping_test.cpp)
  target_compile_features(ARMixOrbitDistanceTests PRIVATE cxx_std_20)
  add_test(NAME VstOrbitVendorDistanceMapping COMMAND ARMixOrbitDistanceTests)
  add_executable(ARMixDearVrPolarPolicyTests tests/dearvr_polar_policy_test.cpp)
  target_compile_features(ARMixDearVrPolarPolicyTests PRIVATE cxx_std_20)
  add_test(NAME VstDearVrPolarPolicy COMMAND ARMixDearVrPolarPolicyTests)
  add_executable(ARMixOrbitControlTests tests/orbit_control_policy_test.cpp)
  target_compile_features(ARMixOrbitControlTests PRIVATE cxx_std_20)
  add_test(NAME VstOrbitControlRatePolicy COMMAND ARMixOrbitControlTests)
  add_executable(ARMixAsioRegistryIdentityTests tests/asio_registry_identity_test.cpp)
  target_compile_features(ARMixAsioRegistryIdentityTests PRIVATE cxx_std_20)
  if(WIN32)
    target_link_libraries(ARMixAsioRegistryIdentityTests PRIVATE advapi32)
  endif()
  add_test(NAME AsioDriverClassRegistryAttestation COMMAND ARMixAsioRegistryIdentityTests)
  add_executable(ARMixDirectFenceTests tests/direct_route_fence_test.cpp)
  target_compile_features(ARMixDirectFenceTests PRIVATE cxx_std_20)
  add_test(NAME P0AsioLiveDirectRouteFence COMMAND ARMixDirectFenceTests)
  add_executable(ARMixAsioPolicyTests tests/asio_startup_policy_test.cpp)
  target_compile_features(ARMixAsioPolicyTests PRIVATE cxx_std_20)
  add_test(NAME AsioFirstBootPriorityPolicy COMMAND ARMixAsioPolicyTests)
  add_executable(ARMixStartupSplashProgressTests tests/startup_splash_progress_test.cpp)
  target_compile_features(ARMixStartupSplashProgressTests PRIVATE cxx_std_20)
  add_test(NAME StartupSplashCheckpointTiming COMMAND ARMixStartupSplashProgressTests)
  add_executable(ARMixEndpointPolicyTests tests/endpoint_identity_policy_test.cpp)
  target_compile_features(ARMixEndpointPolicyTests PRIVATE cxx_std_20)
  add_test(NAME UniqueWindowsEndpointIdentity COMMAND ARMixEndpointPolicyTests)
  add_executable(ARMixBridgeContinuityTests tests/bridge_continuity_gate_test.cpp)
  target_compile_features(ARMixBridgeContinuityTests PRIVATE cxx_std_20)
  add_test(NAME SustainedAsrcContinuityFailback COMMAND ARMixBridgeContinuityTests)
  add_executable(ARMixStreamWatchdogTests tests/independent_stream_watchdog_test.cpp)
  target_compile_features(ARMixStreamWatchdogTests PRIVATE cxx_std_20)
  add_test(NAME IndependentStreamSilenceRecovery COMMAND ARMixStreamWatchdogTests)
  add_executable(ARMixAsioRestartGateTests tests/asio_restart_recovery_gate_test.cpp
    engine/device/AsioRestartRecoveryGate.h)
  target_compile_features(ARMixAsioRestartGateTests PRIVATE cxx_std_20)
  add_test(NAME Asio4AllWdmSettleBoundedDriverTransactionsAndDeferredRebind COMMAND ARMixAsioRestartGateTests)
  add_executable(ARMixRecoveryTests tests/direct_restore_backoff_test.cpp)
  target_compile_features(ARMixRecoveryTests PRIVATE cxx_std_20)
  add_test(NAME BoundedDirectDeviceRecovery COMMAND ARMixRecoveryTests)
  # N-MOD-19: native JUCE CONTROL coordinator tested with fake device/driver
  # status and real diagnostics, but never opening hardware or rendering PCM.
  juce_add_console_app(ARMixNativeDirectRestoreTests
      PRODUCT_NAME "ArSonMix Native Direct Restore Coordinator Contract")
  target_sources(ARMixNativeDirectRestoreTests PRIVATE
      tests/native_direct_restore_coordinator_test.cpp
      src/NativeDirectRestoreCoordinator.h)
  target_compile_features(ARMixNativeDirectRestoreTests PRIVATE cxx_std_20)
  target_link_libraries(ARMixNativeDirectRestoreTests PRIVATE
      juce::juce_core juce::juce_recommended_config_flags)
  add_test(NAME NativeDirectRestoreBoundedRetryAndFaultEvidence
      COMMAND ARMixNativeDirectRestoreTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeDirectRestoreTests)
  add_executable(ARMixClockSizingTests tests/clock_bridge_sizing_test.cpp)
  target_compile_features(ARMixClockSizingTests PRIVATE cxx_std_20)
  add_test(NAME AdaptiveClockPeriodHeadroom COMMAND ARMixClockSizingTests)
  add_executable(ARMixIndependentFormatTests tests/independent_stream_format_fence_test.cpp)
  target_compile_features(ARMixIndependentFormatTests PRIVATE cxx_std_20)
  add_test(NAME IndependentStreamNegotiatedFormatFence COMMAND ARMixIndependentFormatTests)
  # IO-0: pure simultaneous-driver/physical-mask fail-closed policies.
  # Existing AdaptiveClockBridge and ClockBridgeSizing are reused, not forked.
  add_executable(ARMixIo0DualAsioPolicyTests
      tests/dual_asio_capture_probe_policy_test.cpp
      engine/device/DualAsioCaptureProbePolicy.h)
  target_compile_features(ARMixIo0DualAsioPolicyTests PRIVATE cxx_std_20)
  add_test(NAME IO0DualVendorCaptureDriverIdentityAndPhysicalMasks
      COMMAND ARMixIo0DualAsioPolicyTests)
  # IO-1: bounded secondary ASIO producer, device-lease and epoch-fenced ASRC.
  add_executable(ARMixIo1CaptureClockTests
      tests/secondary_capture_clock_stream_test.cpp
      engine/device/SecondaryCaptureClockStream.h)
  target_compile_features(ARMixIo1CaptureClockTests PRIVATE cxx_std_20)
  add_test(NAME IO1SecondaryCaptureDeviceLeaseEpochAndNineClocks
      COMMAND ARMixIo1CaptureClockTests)
  if(WIN32)
    juce_add_console_app(ARMixAsioBackendTests PRODUCT_NAME "ArSonMix ASIO Backend Registration Tests")
    target_sources(ARMixAsioBackendTests PRIVATE tests/asio_backend_registration_test.cpp engine/device/AsioPriorityDeviceManager.h)
    target_compile_definitions(ARMixAsioBackendTests PRIVATE JUCE_ASIO=1)
    target_link_libraries(ARMixAsioBackendTests PRIVATE juce::juce_audio_devices juce::juce_recommended_config_flags advapi32)
    target_compile_features(ARMixAsioBackendTests PRIVATE cxx_std_20)
    add_test(NAME AsioNativeBackendRegistered COMMAND ARMixAsioBackendTests)
    juce_add_console_app(ARMixDualJuceTests PRODUCT_NAME "ArSonMix Independent JUCE Device Tests")
    target_sources(ARMixDualJuceTests PRIVATE tests/juce_independent_device_lifecycle_test.cpp engine/device/JuceIndependentClockDevice.h)
    target_link_libraries(ARMixDualJuceTests PRIVATE juce::juce_audio_devices juce::juce_audio_basics juce::juce_recommended_config_flags)
    target_compile_features(ARMixDualJuceTests PRIVATE cxx_std_20)
    add_test(NAME IndependentJuceDeviceLifecycle COMMAND ARMixDualJuceTests)
    # Actual pinned JUCE ASIO instance #A + separate zero-output capture B.
    # CTest calls --self-test only: unattended CI NEVER opens hardware.
    # Physical --probe is opt-in and does NOT run a second mixer renderer.
    juce_add_console_app(ARMixDualAsioCaptureProbe
        PRODUCT_NAME "ArSonMix Dual ASIO Capture Compatibility Probe")
    target_sources(ARMixDualAsioCaptureProbe PRIVATE
        tools/dual_asio_capture_probe.cpp
        engine/device/DualAsioCaptureProbePolicy.h)
    target_compile_definitions(ARMixDualAsioCaptureProbe PRIVATE JUCE_ASIO=1)
    target_link_libraries(ARMixDualAsioCaptureProbe PRIVATE
        juce::juce_audio_devices juce::juce_audio_basics
        juce::juce_recommended_config_flags advapi32)
    target_compile_features(ARMixDualAsioCaptureProbe PRIVATE cxx_std_20)
    add_test(NAME IO0DualAsioNativeProbeNeverOpensDriversInCI
        COMMAND ARMixDualAsioCaptureProbe --self-test)

    juce_add_console_app(ARMixWasapiProbeTests PRODUCT_NAME "ArSonMix WASAPI Probe Tests")
    target_sources(ARMixWasapiProbeTests PRIVATE tests/wasapi_capability_probe_test.cpp engine/device/WasapiCapabilityProbe.h)
    target_link_libraries(ARMixWasapiProbeTests PRIVATE juce::juce_core ole32 uuid juce::juce_recommended_config_flags)
    target_compile_features(ARMixWasapiProbeTests PRIVATE cxx_std_20)
    add_test(NAME WasapiCapabilityProbe COMMAND ARMixWasapiProbeTests)
    juce_add_console_app(ARMixEndpointGuardTests PRODUCT_NAME "ArSonMix Windows Endpoint Identity Guard Tests")
    target_sources(ARMixEndpointGuardTests PRIVATE tests/wasapi_endpoint_identity_guard_test.cpp engine/device/WasapiEndpointIdentityGuard.h)
    target_link_libraries(ARMixEndpointGuardTests PRIVATE juce::juce_core ole32 uuid juce::juce_recommended_config_flags)
    target_compile_features(ARMixEndpointGuardTests PRIVATE cxx_std_20)
    add_test(NAME WindowsEndpointIdentityGuard COMMAND ARMixEndpointGuardTests)
  endif()
  add_executable(ARMixLifecycleTests tests/session_lifecycle_test.cpp)
  target_compile_features(ARMixLifecycleTests PRIVATE cxx_std_20)
  add_test(NAME DeviceSessionLifecycle COMMAND ARMixLifecycleTests)
  add_executable(ARMixPolicyTests tests/audio_profile_policy_test.cpp)
  target_compile_features(ARMixPolicyTests PRIVATE cxx_std_20)
  add_test(NAME CapabilityAudioProfilePolicy COMMAND ARMixPolicyTests)
  add_executable(ARMixPeriodEvidenceTests tests/period_capability_evidence_test.cpp)
  target_compile_features(ARMixPeriodEvidenceTests PRIVATE cxx_std_20)
  add_test(NAME NativeDriverPeriodEvidence COMMAND ARMixPeriodEvidenceTests)
  add_executable(ARMixClockBridgeTests tests/adaptive_clock_bridge_test.cpp)
  target_compile_features(ARMixClockBridgeTests PRIVATE cxx_std_20)
  add_test(NAME AdaptiveDualClockBridge COMMAND ARMixClockBridgeTests)
  add_executable(ARMixVirtualClockSoakTests tests/adaptive_clock_virtual_soak_test.cpp)
  target_compile_features(ARMixVirtualClockSoakTests PRIVATE cxx_std_20)
  add_test(NAME IndependentClockASRCDriftJitterSoak COMMAND ARMixVirtualClockSoakTests)
  set_tests_properties(IndependentClockASRCDriftJitterSoak PROPERTIES TIMEOUT 30)
  # Live-safe logical FX move: deterministic x64 atomic order + output de-click.
  add_executable(ARMixFxOrderTests tests/fx_order_atomic_test.cpp)
  target_compile_features(ARMixFxOrderTests PRIVATE cxx_std_20)
  add_test(NAME FxAtomicOrderAndOutputRamp COMMAND ARMixFxOrderTests)
  add_executable(ARMixFxBypassEnvelopeTests tests/fx_bypass_envelope_test.cpp)
  target_compile_features(ARMixFxBypassEnvelopeTests PRIVATE cxx_std_20)
  add_test(NAME P0FXBypassSampleAccurateDeClick COMMAND ARMixFxBypassEnvelopeTests)
  add_executable(ARMixMixerWindowPlacementTests tests/mixer_window_placement_test.cpp)
  target_compile_features(ARMixMixerWindowPlacementTests PRIVATE cxx_std_20)
  add_test(NAME MixerWindowPlacementKeepsCompactBoundsOnVisibleDisplay COMMAND ARMixMixerWindowPlacementTests)
  add_dependencies(ARMixMixerRoutingTests ARMixMixerWindowPlacementTests)

  add_executable(ARMixCrackleWindowTests tests/crackle_evidence_window_test.cpp)
  target_compile_features(ARMixCrackleWindowTests PRIVATE cxx_std_20)
  add_test(NAME P0PreMarkerFiveSecondEvidenceWindow COMMAND ARMixCrackleWindowTests)
  add_executable(ARMixCaptureBoundaryTests tests/capture_boundary_evidence_test.cpp)
  target_compile_features(ARMixCaptureBoundaryTests PRIVATE cxx_std_20)
  add_test(NAME P0CaptureZeroHeadBoundaryCandidates COMMAND ARMixCaptureBoundaryTests)
  add_executable(ARMixCadenceTests tests/callback_cadence_evidence_test.cpp)
  target_compile_features(ARMixCadenceTests PRIVATE cxx_std_20)
  add_test(NAME P0RenderCallbackVariableQuantumCadence COMMAND ARMixCadenceTests)
  add_executable(ARMixHealthTests tests/realtime_health_histogram_test.cpp)
  target_compile_features(ARMixHealthTests PRIVATE cxx_std_20)
  add_test(NAME RealtimeHealthHistogram COMMAND ARMixHealthTests)
  add_executable(ARMixDiagnosticTests tests/diagnostic_tone_test.cpp)
  target_compile_features(ARMixDiagnosticTests PRIVATE cxx_std_20)
  add_test(NAME P0DiagnosticTone COMMAND ARMixDiagnosticTests)
  juce_add_console_app(ARMixVaultTests PRODUCT_NAME "ArSonMix Selective VST3 Vault Tests")
  target_sources(ARMixVaultTests PRIVATE tests/plugin_vault_test.cpp src/PluginVault.h src/PortableWorkspace.h)
  target_link_libraries(ARMixVaultTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixVaultTests PRIVATE cxx_std_20)
  add_test(NAME SelectiveVst3BundleVaultImport COMMAND ARMixVaultTests)
  # Exercise the real catalog and native scan-folder readback/persistence.
  juce_add_console_app(ARMixPluginCatalogTests PRODUCT_NAME "ArSonMix Native Plugin Catalog Tests")
  target_sources(ARMixPluginCatalogTests PRIVATE tests/plugin_catalog_persistence_test.cpp src/PluginCatalog.h)
  target_link_libraries(ARMixPluginCatalogTests PRIVATE juce::juce_audio_processors
      juce::juce_cryptography juce::juce_events juce::juce_recommended_config_flags)
  target_compile_definitions(ARMixPluginCatalogTests PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_compile_features(ARMixPluginCatalogTests PRIVATE cxx_std_20)
  add_test(NAME NativePluginCatalogScanFolderPersistence COMMAND ARMixPluginCatalogTests)
  juce_add_console_app(ARMixBackupTests PRODUCT_NAME "ArSonMix Verified Native Studio Backup Tests")
  target_sources(ARMixBackupTests PRIVATE tests/studio_backup_test.cpp src/StudioBackup.h src/PortableWorkspace.h)
  target_link_libraries(ARMixBackupTests PRIVATE juce::juce_core juce::juce_cryptography
      juce::juce_events juce::juce_recommended_config_flags)
  target_compile_features(ARMixBackupTests PRIVATE cxx_std_20)
  add_test(NAME VerifiedPortableStudioBackup COMMAND ARMixBackupTests)
  juce_add_console_app(ARMixWorkspaceTests PRODUCT_NAME "ArSonMix Portable Workspace Tests")
  target_sources(ARMixWorkspaceTests PRIVATE tests/portable_workspace_test.cpp src/PortableWorkspace.h src/NativePresetArchive.h)
  target_link_libraries(ARMixWorkspaceTests PRIVATE juce::juce_core juce::juce_cryptography
      juce::juce_recommended_config_flags)
  target_compile_features(ARMixWorkspaceTests PRIVATE cxx_std_20)
  add_test(NAME PortableStudioUsbRelocation COMMAND ARMixWorkspaceTests)
  add_executable(ARMixRTTests tests/realtime_control_test.cpp)
  target_compile_features(ARMixRTTests PRIVATE cxx_std_20)
  add_test(NAME RealtimeControlPrimitives COMMAND ARMixRTTests)
  juce_add_console_app(ARMixPresetTests PRODUCT_NAME "ArSonMix Native Preset Tests")
  target_sources(ARMixPresetTests PRIVATE tests/native_preset_roundtrip_test.cpp src/NativePresetArchive.h)
  target_link_libraries(ARMixPresetTests PRIVATE juce::juce_core juce::juce_cryptography
      juce::juce_recommended_config_flags)
  target_compile_features(ARMixPresetTests PRIVATE cxx_std_20)
  add_test(NAME NativePresetZipRoundTrip COMMAND ARMixPresetTests)
  juce_add_console_app(ARMixShowSchemaTests PRODUCT_NAME "ArSonMix Show V2 Wire Schema Tests")
  target_sources(ARMixShowSchemaTests PRIVATE tests/native_show_schema_test.cpp src/NativeShowSchema.h)
  target_link_libraries(ARMixShowSchemaTests PRIVATE juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixShowSchemaTests PRIVATE cxx_std_20)
  add_test(NAME P4NativeShowSnapshotV2WireRoundTrip COMMAND ARMixShowSchemaTests)
  juce_add_console_app(ARMixLiveShowCaptureTests PRODUCT_NAME "ArSonMix Live Native Dry Show Capture Tests")
  target_sources(ARMixLiveShowCaptureTests PRIVATE tests/native_live_show_capture_test.cpp src/NativeLiveShowCapture.h src/NativeDryShowRecall.h src/NativeShowStore.h)
  target_link_libraries(ARMixLiveShowCaptureTests PRIVATE juce::juce_core juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixLiveShowCaptureTests PRIVATE cxx_std_20)
  add_test(NAME P4NativeAcknowledgedDryShowCaptureAndStorage COMMAND ARMixLiveShowCaptureTests)

  juce_add_console_app(ARMixShowStoreTests PRODUCT_NAME "ArSonMix Native Studio Shows Generation Tests")
  target_sources(ARMixShowStoreTests PRIVATE tests/native_show_store_test.cpp src/NativeShowStore.h src/NativeShowSchema.h)
  target_link_libraries(ARMixShowStoreTests PRIVATE juce::juce_core juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixShowStoreTests PRIVATE cxx_std_20)
  add_test(NAME P4ImmutableNativeShowsAndVendorStateRoundTrip COMMAND ARMixShowStoreTests)
  # Full-size stable ChannelId MixerSession document (never the fixed ShowV2).
  juce_add_console_app(ARMixDurableMixerSessionTests PRODUCT_NAME "ArSonMix Durable Dynamic Mixer Session Tests")
  target_sources(ARMixDurableMixerSessionTests PRIVATE tests/native_mixer_session_store_test.cpp
      src/NativeMixerSessionDocument.h src/NativeMixerSessionStore.h)
  target_link_libraries(ARMixDurableMixerSessionTests PRIVATE
      ARMixArVerbCore juce::juce_audio_devices juce::juce_audio_processors juce::juce_cryptography juce::juce_recommended_config_flags)
  target_compile_features(ARMixDurableMixerSessionTests PRIVATE cxx_std_20)
  target_compile_definitions(ARMixDurableMixerSessionTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  if(ARMIX_NATIVE_RAPPSON_CANDIDATE)
    target_compile_definitions(ARMixDurableMixerSessionTests PRIVATE ARMIX_NATIVE_RAPPSON_CANDIDATE=1 ARMIX_RAPPSON_SHARED_INTER=1)
    target_link_libraries(ARMixDurableMixerSessionTests PRIVATE ARMixReverbInterFont)
  endif()
  add_test(NAME P0DynamicMixerSessionDocumentAndCrashSafeRecovery COMMAND ARMixDurableMixerSessionTests)
  add_test(NAME P0LivePortableMixerSaveOverwriteAndRecovery
      COMMAND ARMixDurableMixerSessionTests --live-save-regression)
  # H1 OS-global shortcut registration and stable identity are control-only.
  juce_add_console_app(ARMixNativeHotkeyTests PRODUCT_NAME "ArSonMix Native Hotkey Registry Tests")
  target_sources(ARMixNativeHotkeyTests PRIVATE tests/native_hotkey_registry_test.cpp
      src/NativeHotkeyRegistry.h src/NativeHotkeyCommandPlan.h)
  target_link_libraries(ARMixNativeHotkeyTests PRIVATE
      juce::juce_core juce::juce_recommended_config_flags)
  if(WIN32)
    target_link_libraries(ARMixNativeHotkeyTests PRIVATE user32 comctl32)
  endif()
  target_compile_features(ARMixNativeHotkeyTests PRIVATE cxx_std_20)
  add_test(NAME H1NativeGlobalShortcutRegistrationConflictAndPersistence
      COMMAND ARMixNativeHotkeyTests)
  # H2 hosted VST3 ParamID remapping / automation flags; no hardware needed.
  juce_add_console_app(ARMixFxParamHotkeyTests PRODUCT_NAME "ArSonMix FX Parameter Hotkey Tests")
  target_sources(ARMixFxParamHotkeyTests PRIVATE
      tests/native_fx_parameter_hotkey_test.cpp src/NativeFxParameterHotkey.h)
  target_link_libraries(ARMixFxParamHotkeyTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixFxParamHotkeyTests PRIVATE cxx_std_20)
  add_test(NAME H2HostedParamIdStableAndAutomationSafe COMMAND ARMixFxParamHotkeyTests)

  # Presentation-only native identity; no audio-thread access.
  juce_add_console_app(ARMixChannelAppearanceTests PRODUCT_NAME "ArSonMix Channel Appearance Tests")
  target_sources(ARMixChannelAppearanceTests PRIVATE
      tests/native_channel_appearance_store_test.cpp src/NativeChannelAppearanceStore.h
      src/NativeNamedPatchStore.h)
  target_link_libraries(ARMixChannelAppearanceTests PRIVATE
      juce::juce_core juce::juce_recommended_config_flags)
  target_compile_features(ARMixChannelAppearanceTests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(ARMixChannelAppearanceTests PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
  endif()
  add_test(NAME NativeChannelIdentityDiskAckAndExactId COMMAND ARMixChannelAppearanceTests)

  # Eight-band native PEQ: deterministic sweep, stereo isolation, RT no-heap,
  # smoothing and Nyquist guards. Built with the existing Windows native lane.
  add_executable(ARMixNativeChannelEqTests tests/builtin_channel_eq_test.cpp
      engine/builtin_fx/BuiltInFxCatalog.h engine/builtin_fx/ChannelEq.h)
  target_compile_features(ARMixNativeChannelEqTests PRIVATE cxx_std_20)
  add_test(NAME NativePEQEightBandsRTAndFrequencyResponse COMMAND ARMixNativeChannelEqTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeChannelEqTests)

  # Graphic EQ 31: ISO one-third-octave centres, stereo PCM, Nyquist and RT ramps.
  add_executable(ARMixGraphicEq31CoreTests tests/graphic_eq31_core_test.cpp
      engine/builtin_fx/GraphicEq31Core.h)
  target_compile_features(ARMixGraphicEq31CoreTests PRIVATE cxx_std_20)
  add_test(NAME GraphicEq31FrequencyResponseAndRealtimeStability
      COMMAND ARMixGraphicEq31CoreTests)
  add_test(NAME GraphicEq31OriginalSvgLayersAndDynamicThumb
      COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/graphic_eq31_svg_layers_test.py")
  add_executable(ARMixGraphicEq31SpectrumTests tests/graphic_eq31_spectrum_test.cpp)
  target_compile_features(ARMixGraphicEq31SpectrumTests PRIVATE cxx_std_20)
  add_test(NAME GraphicEq31SpectrumTelemetry COMMAND ARMixGraphicEq31SpectrumTests)
  add_executable(ARMixBrowserLandingPresentationTests tests/browser_landing_presentation_test.cpp)
  target_compile_features(ARMixBrowserLandingPresentationTests PRIVATE cxx_std_20)
  add_test(NAME BrowserLandingPresentation COMMAND ARMixBrowserLandingPresentationTests)
  # GEQ31 has ONE official Pages/WebView2 editor. The actual native
  # processor must ACK typed 31-band and Output requests AFTER the PCM
  # callback, with atomic recall and device-restart safety; never JS PCM.
  juce_add_console_app(ARMixGraphicEq31WebViewTests PRODUCT_NAME
      "ArSonMix GEQ31 WebView Native Control Tests")
  target_sources(ARMixGraphicEq31WebViewTests PRIVATE
      tests/graphic_eq31_webview_control_test.cpp
      engine/builtin_fx/GraphicEq31Processor.h)
  target_link_libraries(ARMixGraphicEq31WebViewTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixGraphicEq31WebViewTests PRIVATE cxx_std_20)
  if(MSVC)
    target_compile_options(ARMixGraphicEq31WebViewTests PRIVATE
      "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
  endif()
  add_test(NAME GraphicEq31WebViewAudioAckAndAtomic31Bands
      COMMAND ARMixGraphicEq31WebViewTests)
  add_dependencies(ARMixMixerRoutingTests
      ARMixGraphicEq31CoreTests ARMixGraphicEq31WebViewTests)

  # Zero-lookahead native compressor DSP: zero PDC, stereo-linked peak,
  # soft knee, dry/wet, parameter validation and variable sample rates.
  add_executable(ARMixNativeCompressorTests tests/builtin_channel_compressor_test.cpp
      engine/builtin_fx/ChannelCompressor.h)
  target_compile_features(ARMixNativeCompressorTests PRIVATE cxx_std_20)
  add_test(NAME NativeCompressorZeroLatencyAndLinkedStereoPCM COMMAND ARMixNativeCompressorTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeCompressorTests)
  # Real JUCE FX processor lifecycle: retain last AUDIO-applied Compressor
  # settings across rate/buffer restarts even when CONTROL ACK is unpolled.
  juce_add_console_app(ARMixNativeCompressorLifecycleTests PRODUCT_NAME
      "ArSonMix Native Compressor Device Restart Tests")
  target_sources(ARMixNativeCompressorLifecycleTests PRIVATE
      tests/native_compressor_processor_lifecycle_test.cpp
      engine/builtin_fx/ChannelCompressorProcessor.h)
  target_link_libraries(ARMixNativeCompressorLifecycleTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixNativeCompressorLifecycleTests PRIVATE cxx_std_20)
  add_test(NAME NativeCompressorDeviceRestartAckAndShowPCM
      COMMAND ARMixNativeCompressorLifecycleTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeCompressorLifecycleTests)

  add_executable(ARMixNativeVocalThrowTests tests/builtin_vocal_throw_test.cpp
      engine/builtin_fx/VocalThrow.h)
  target_compile_features(ARMixNativeVocalThrowTests PRIVATE cxx_std_20)
  add_test(NAME NativeVocalThrowPhraseCaptureManualAutoAndNoHeap COMMAND ARMixNativeVocalThrowTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeVocalThrowTests)
  # A stopped ASIO callback must not execute old, UI-rejected THROW cues
  # on resume. Exercise the real JUCE processor and its SPSC completion.
  juce_add_console_app(ARMixVocalThrowCancelTests PRODUCT_NAME
      "ArSonMix Vocal Delay Expired Cue Safety Tests")
  target_sources(ARMixVocalThrowCancelTests PRIVATE
      tests/native_vocal_throw_cancel_test.cpp
      engine/builtin_fx/VocalThrowProcessor.h)
  target_link_libraries(ARMixVocalThrowCancelTests PRIVATE
      juce::juce_audio_processors juce::juce_recommended_config_flags)
  target_compile_features(ARMixVocalThrowCancelTests PRIVATE cxx_std_20)
  add_test(NAME NativeVocalThrowExpiredCueCancellation COMMAND ARMixVocalThrowCancelTests)
  add_dependencies(ARMixMixerRoutingTests ARMixVocalThrowCancelTests)
  add_executable(ARMixNativeMusicTempoTests tests/native_music_tempo_test.cpp
      engine/core/NativeMusicTempoMonitor.h)
  target_compile_features(ARMixNativeMusicTempoTests PRIVATE cxx_std_20)
  add_test(NAME NativeMusicTempoSourceOnsetsAndFallback COMMAND ARMixNativeMusicTempoTests)
  add_dependencies(ARMixMixerRoutingTests ARMixNativeMusicTempoTests)


  add_executable(ARMixNativeMasterLoudnessTests tests/native_master_loudness_test.cpp engine/dsp/NativeMasterLoudness.h)
  target_compile_features(ARMixNativeMasterLoudnessTests PRIVATE cxx_std_20)
  target_link_libraries(ARMixNativeMasterLoudnessTests PRIVATE Threads::Threads)
  add_test(NAME P1KMeasuredNativeBS1770StereoAnd4xTruePeak COMMAND ARMixNativeMasterLoudnessTests)

endif()

# Opt-in LAN development slice, intentionally absent from public packages.
option(ARMIX_ARSONLINK_LAN_DEV "Build private ArSonLink LAN owner and test helper" OFF)
if(ARMIX_ARSONLINK_LAN_DEV)
  if(NOT ARMIX_NATIVE_MIXER_PRIMARY)
    message(FATAL_ERROR "ArSonLink development requires the canonical native mixer")
  endif()
  if(NOT DEFINED ARMIX_ARSONLINK_OPENSSL_VERSION OR ARMIX_ARSONLINK_OPENSSL_VERSION VERSION_LESS 3.0)
    message(FATAL_ERROR "Supply the exact reviewed OpenSSL 3 version for this developer build")
  endif()
  find_package(OpenSSL ${ARMIX_ARSONLINK_OPENSSL_VERSION} EXACT REQUIRED)
  find_package(Threads REQUIRED)
  # The SPAKE2 primitive is isolated from OpenSSL in its own translation unit.
  if(NOT EXISTS "${ARMIX_ARSONLINK_PAKE_ROOT}/include/openssl/curve25519.h" OR NOT EXISTS "${ARMIX_ARSONLINK_PAKE_ARCHIVE}")
    message(FATAL_ERROR "Supply the pinned prefixed BoringSSL crypto archive and source root")
  endif()
  add_library(ArSonLinkPake STATIC src/remote/RemoteSupportPake.cpp)
  target_include_directories(ArSonLinkPake PRIVATE "${ARMIX_ARSONLINK_PAKE_ROOT}/include")
  target_compile_features(ArSonLinkPake PRIVATE cxx_std_20)
  target_compile_definitions(ArSonLinkPake PRIVATE BORINGSSL_PREFIX=ARSON_PAKE)
  target_link_libraries(ArSonLinkPake PRIVATE "${ARMIX_ARSONLINK_PAKE_ARCHIVE}")
  if(WIN32)
    target_link_libraries(ArSonLinkPake PRIVATE bcrypt ws2_32)
  endif()
  add_executable(ArSonLinkDevHelper src/remote/LanHelperCli.cpp src/remote/LanTransport.cpp)
  target_compile_features(ArSonLinkDevHelper PRIVATE cxx_std_20)
  target_compile_definitions(ArSonLinkDevHelper PRIVATE ARMIX_ARSONLINK_PAKE=1)
  target_link_libraries(ArSonLinkDevHelper PRIVATE ArSonLinkPake OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
  if(WIN32)
    target_link_libraries(ArSonLinkDevHelper PRIVATE ws2_32)
  endif()
  target_sources(ARMixConsole PRIVATE src/remote/LanTransport.cpp third_party/nayuki-qrcodegen/qrcodegen.cpp)
  target_compile_definitions(ARMixConsole PRIVATE ARMIX_ARSONLINK_LAN_DEV=1 ARMIX_ARSONLINK_PAKE=1)
  target_link_libraries(ARMixConsole PRIVATE ArSonLinkPake OpenSSL::SSL OpenSSL::Crypto Threads::Threads)
  if(WIN32)
    target_link_libraries(ARMixConsole PRIVATE ws2_32)
  endif()
endif()
