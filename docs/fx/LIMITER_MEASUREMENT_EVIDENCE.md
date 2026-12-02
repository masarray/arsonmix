# Native Limiter measurement foundation — NOT YET
2026-11-30; isolated branch only. Supersedes the measurement-open item in LIMITER_GATE_A_EVIDENCE.md, not the open qualification gates.

Implemented worker/offline NativeProgramLoudness (not registered in mixer): 400 ms M and I gating at 100 ms hop, 3 s S and LRA at 100 ms hop, -70 absolute/-10 I and -20 LRA relative gates; exact per-bin energy sums in bounded 0.1 LU histogram, rate-transformed K weighting, Annex 2 reference FIR at 48 kHz, 8-phase Blackman-sinc for 44.1 kHz, 4-phase at 88.2, 2-phase at >=96 kHz; max sample plus interpolated peak, completed 100 ms peak window, held peak and offline tail flush without padding energy. Candidate rates only, not certified. Gap/invalid block restarts segment, explicit reset independent from DSP, mono/stereo, unsupported rates unavailable. Worker-owned value object, 40,992 bytes on Linux x64, no callback thread/queue or master meter change. Existing MAIN analyzer remains unchanged until compatibility reconciliation; no duplicate processing of the same tap in production yet. Shared production analysis transport/admission is still open.

Reference: ITU-R BS.1770-5 Annexes 1/2 (https://www.itu.int/rec/R-REC-BS.1770-5-202311-I), EBU Tech 3342 2023 (https://tech.ebu.ch/docs/tech/tech3342.pdf). Only generated synthetic signals, no official test audio or licensed music assets.

Exact locally compiled and uploaded Git blob IDs:
- NativeProgramLoudness.h bc05542218edd20133cd5426b1825154f93a7343
- native_program_loudness_test.cpp 13be3bd3d3733a3f7a420f59147fda2379a20ad7
- native_limiter_lab.cpp 63a104dd386f7146f3967435d323905b8b8e895d
- tools/native-limiter/CMakeLists.txt 93977bdf617313dcc08db5901e1d11d6eb
- Unchanged LimiterCore.h 7b578578f426a117b014a3bf3d3a8bc451ebf953, native_limiter_test.cpp 2759dacc56d7bd93f96a583cfe5c4627659de7ec.

Actual Linux execution, GCC 14.2.0, same shared Xeon VM as first evidence:
```sh
cmake -S tools/native-limiter -B /tmp/limiter-cmake -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/limiter-cmake --parallel 3
ctest --test-dir /tmp/limiter-cmake --output-on-failure
clang++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I. tests/native_program_loudness_test.cpp -o /tmp/program-loudness-san
ASAN_OPTIONS=detect_leaks=1 /tmp/program-loudness-san
```
CMake build PASS; CTest 2/2 PASS (1.35 s total); measurement sanitizer PASS. M/S/I 997 Hz stereo -20.0004/-20/-20 LUFS, TP -19.9912 dBTP. Mono I within 0.1 LU of -23.01. Phase-shifted 12 kHz tone TP -0.917352 at nominal -1 dBFS waveform. Four EBU Tech 3342 table 1 generated synthetic LRA cases: expected 10,5,20,15 LU; measured 10,5,20,15 LU (within ±1 LU). Startup, silence, gap, invalid PCM, finalize/tail and unsupported rate tests PASS. No official EBU file hashes or authentic programme cases 5/6 yet.

Independent FFmpeg 7.1.5 ebur128 comparison, 3 s 997 Hz -20 dBFS stereo:
| Rate | Native I LUFS | Native dBTP | FFmpeg I / TP (0.1 dB resolution) |
|---:|---:|---:|---:|
|44100|-19.999383|-19.998468|-20.0 / -20.0|
|48000|-19.999965|-19.991151|-20.0 / -20.0|
|88200|-20.002175|-19.987728|-20.0 / -20.0|
|96000|-20.002320|-19.987496|-20.0 / -20.0|
|176400|-20.002871|-19.986606|-20.0 / -20.0|
|192000|-20.002907|-19.986547|-20.0 / -20.0|

Same 8 s transient fixture as prior evidence: native M -8.7939, S -8.6109, I -8.6097 LUFS, LRA 0.00765 LU, TP -0.4603 dBTP; independent FFmpeg I -8.6, TP -0.2. The ~0.26 dB TP difference needs reference-vector qualification; do not infer ground truth from FFmpeg alone. WAV output byte-identical (cmp PASS) before/after measurement integration for this fixture. Lab JSON now includes native M/S/I/LRA/held dBTP and validity/gap flags, and unsupported rate state.

Remaining: official EBU v5 vectors and provenance, TP worst-case/high-frequency and gate-boundary tests, worker admission/performance, long stress and transport lifecycle; presets still candidates, no real programme audition/GUI/rack/Windows qualification. Isolated CMake is the local/Windows lab build path, not the full production mixer. No changes to main or reliability branches.
