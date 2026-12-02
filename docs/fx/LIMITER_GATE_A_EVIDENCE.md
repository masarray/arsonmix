# Native Limiter — isolated Gate A evidence (partial, NOT YET)
2026-11-30. Source parent b8100754e48468e6bd2c5ef25eb1012b0ebabf49; canonical Revision 1.2 unchanged.

## Implemented
- One dependency-free C++20 stereo-linked core, prepared immutable settings, six **candidate** presets, fixed and adaptive release, immediate ceiling, 5 ms drive slew, finite-input containment, one pass, no audio delay or dynamic state allocation. No host registration yet.
- Standalone stereo float32 PCM -> IEEE float WAV lab with JSON peak/GR metrics, preset/parameter selection and 1/32/64-instance benchmark.
- Local regression and sanitizer test. Source blobs of the executed files:
  - LimiterCore.h: 7b578578f426a117b014a3bf3d3a8bc451ebf953
  - native_limiter_test.cpp: 2759dacc56d7bd93f96a583cfe5c4627659de7ec
  - native_limiter_lab.cpp: 766a85011f13ef6911508096ad9e61992f99bc82
- Default Balanced uses -1 dBFS (consistent with default settings); Smooth Vocal uses -2 dBFS as conservative candidate. Delivery targets and preset output lock not implemented yet. No claimed FabFilter parity.

## Actual execution
Linux shared VM, Intel Xeon Platinum 8370C @ 2.80 GHz, GCC 14.2.0, Clang ASan/UBSan with leak detection, FFmpeg 7.1.5. Git clone unavailable (DNS); compiled exact three source files locally and verified their Git blob hashes on upload. No Windows, production host, or physical listening qualification.
From repository root:
```sh
g++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -Werror -I. tests/native_limiter_test.cpp -o limiter-test
./limiter-test
g++ -std=c++20 -O3 -Wall -Wextra -Wpedantic -Werror -I. tools/native_limiter_lab.cpp -o limiter-lab
clang++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -I. tests/native_limiter_test.cpp -o limiter-test-san
ASAN_OPTIONS=detect_leaks=1 ./limiter-test-san
./limiter-lab benchmark > benchmark.csv
ffmpeg -i input.wav -ac 2 -ar 48000 -f f32le input.f32le
./limiter-lab render input.f32le adaptive.wav 48000 balanced-live-stream
./limiter-lab render input.f32le fixed.wav 48000 balanced-live-stream 0 -1 180
ffmpeg -i adaptive.wav -af ebur128=peak=true -f null -
```

Release and sanitizer both PASS: six rates, six candidate presets, partition invariance, strict representable sample ceiling, same-sample impulse, bitwise unity (including negative zero and subnormal), stereo link, invalid-channel isolation, fixed release time constant, 1000 construct/prepare/reset cycles. C++ new/new[] counter observed zero in instrumented processing calls. Core 112 bytes (Linux x64). This does not cover all allocators, host lifecycle, transport or concurrency.
Benchmark: see LIMITER_GATE_A_CPU.csv (600 timed blocks per scenario after 50 warmup blocks, wall time, input refill outside timed region). 128-frame 1-instance p99 1.139–1.760 us; 480-frame p99 4.808–78.437 us. 32-instance p99 exceeds 5% in several scenarios; max 6.806 ms at 480 frames. Median 32-instance heavy 42.12 us/128 and 159.174 us/480. Shared-runner scheduling variability observed; budget NOT PASS, no low-spec/compressor comparison or whole-path profiling. Do not infer production deadlines from median.

## Objective tuning and offline measurement
Synthetic 48 kHz, 5 s stereo identical sine, amplitude 1.5, ceiling -1 dBFS, analysis on final 2 s (least-squares fundamental subtraction, RMS residual/fundamental). First adaptive variant was worse than fixed at these frequencies; one measured refinement changed Natural slow release 220 -> 300 ms and density weighting. The retained candidate improved against fixed 180 ms for these specific tests:
| Hz | fixed THD+N % | initial adaptive % | retained adaptive % |
|---:|---:|---:|---:|
|20|2.34212|2.98385|1.52154|
|30|1.66646|2.10015|1.06344|
|50|1.06345|1.32656|0.66709|
|100|0.56293|0.69621|0.34745|
|997|0.08803|0.09815|0.07384|
All sample peak -1.00000029 dBFS, max GR 4.521825471 dB. Retained tuning not listening validated or level matched; no claim of optimality.
Synthetic 8 s stereo bass/transient fixture (48 kHz, seed 20261130): adaptive -8.6 LUFS-I, fixed -9.2 LUFS-I, both -0.2 dBTP per independent FFmpeg ebur128 summary; sample peak -1 dBFS and max GR 6.75733415 dB. LRA 0.0 LU both on this fixture. This demonstrates ISP despite compliant sample peak, not a certified meter. Offline external reference only: canonical native insert M/S/I/LRA/TP analyzer, EBU vectors, all-rate measurement and demand-driven transport remain open.

## Remaining gate work
A incomplete: native measurement foundation and reference vectors, scalar reference/transport saturation and sequence wrap tests, comprehensive automation, IMD/sweep and representative real audio renders, performance target and memory profiling.
B open: listening, level-matched program tuning, native measurement qualification, GUI/ACK/preset persistence, resource/admission stress, Windows candidate.
C open: compatible HEAD reconciliation, existing rack processor/catalog/editor integration, targeted/full exact-SHA Windows/Chromium qualification. No merge, force push, production changes or release. Continue from this branch without restarting or retuning without evidence.
