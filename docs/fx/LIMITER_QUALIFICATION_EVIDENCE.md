# Native Limiter objective / integrated qualification evidence — NOT YET

Canonical contract: [PRD/ARD/TRD](LIMITER_PRD_ARD_TRD.md). No changes to the validated DSP or production sources in this iteration.

## Actual executed objective tests

Source `tools/native_limiter_objective.cpp` Git blob `228576e691f9b4fef063facbe2d41337d39c3625`, exact core blob `b5ec046b9c34c98c1a9c185380f20b4d0262bd67` (verified by local git hash-object). Debian GCC 14.2.0, x86-64, 48 kHz, 128-frame processing, C++20 Release -O3. Run:
```sh
g++ -std=c++20 -O3 -Wall -Wextra -Iengine/builtin_fx tools/native_limiter_objective.cpp -o objective
./objective > objective.csv 2> transient.csv
```
192 rows; all actual GR, stereo link and sample ceiling assertions passed. Coherent one-second Fourier measurement after one second warmup. 1/3/6/10 dB actual GR, 4 response profiles. CSV Git blob hash of local executed results `8c1cd6d2a5c980b46607a05ae6423a5ac762238e`; transient CSV hash `7820d88d884b3b812456006051482aa76c4d7018`.

At 6 dB GR:

| Signal | Fixed 180 ms | Natural | Punch | Smooth |
|---|---:|---:|---:|---:|
| 20 Hz THD+N % | 3.2280 | 2.1251 | 3.2280 | 1.8638 |
| 50 Hz THD+N % | 1.4982 | 0.9480 | 1.4982 | 0.8231 |
| 997 Hz THD+N % | 0.1086 | 0.0831 | 0.1086 | 0.0786 |
| SMPTE-style 60+7000 Hz selected sidebands dBc | -51.49 | -55.74 | -51.49 | -57.04 |
| 19+20 kHz selected IMD products dBc | -58.45 | -62.88 | -58.45 | -64.21 |
| 6007 Hz selected folded harmonic bins dBc | -36.37 | -39.43 | -36.37 | -40.46 |

Stepped HF frequencies 3001, 6007, 10007, 14009, 19001 Hz; selected folded harmonics through order 15, not complete alias energy or a continuous sweep. Transient 63.2% linear deficit recovery after same-sample impulse: fixed 180.021 ms, Natural 94.8333, Punch 62.1458, Smooth 123.688. Punch may match fixed at sustained 6 dB due to the slow recovery bound; has distinct transient response. Retain candidate settings pending subjective listening, no arbitrary distortion threshold or algorithm retuning.

## Real programme listening material

[20 pairs / 40 WAV](https://github.com/masarray/arsonmix/actions/runs/46383837626/artifacts/15360200689), exact production core, five licensed source recordings, 1/3/6/10 dB GR, 0.0 LU match at displayed FFmpeg resolution. Source and derived-file hashes and attribution included. Bass is within a mixed recording, not isolated stem. 10 dB bass-mix GR reconstructed peak +1.24 dBTP before offline level match; sample bound -1 dBFS retained. TP advisory is not TP limiting. No listening performed by the assistant; no Pro-L 2 parity assertion.

## Integrated acceptance

- [Previous integrated build](https://github.com/masarray/arsonmix/actions/runs/46376684864/job/141705873155): 127/127 CTest, 313/313 Node, packaging rejected missing required spatial features. No guard weakened.
- [Current candidate run](https://github.com/masarray/arsonmix/actions/runs/46383837519): exact production candidate 424ecf9271d8aa4e1d382092dcfc7d241db80512. Correct canonical spatial flags, factory stage and independent allowlist/PE/resource verification. Native and standalone jobs pass; actual Chromium four suites pass. Full Windows artifact status not yet confirmed at report creation.
- [Compatibility rehearsal](https://github.com/masarray/arsonmix/actions/runs/46383837626/job/141729133230): feature-only patch (14 production files) clean on pinned reliability 97d60d5c3c84b42df81a15b5d3fc52c39cd9db42, relevant Node contracts pass. Disposable checkout, no branch merge or push. This is not a combined Windows binary qualification.
- [Actual rack and portable preset regression](https://github.com/masarray/arsonmix/actions/runs/46384626292): test-only commit 78fe527f504a7df2dc704eac1aad1680b72de1ce; status pending at report creation.

## Remaining acceptance

Official EBU test sequences use is restricted by [EBU terms](https://tech.ebu.ch/files/live/sites/tech/files/shared/testmaterial/use%20of%20EBU%20AUDIO%20test%20sequences.pdf), including limits on business/commercial use and redistribution. No official WAV downloaded, copied or committed without authorization. Existing generated EBU-pattern vectors and independent FFmpeg cross-check are not official corpus conformance. Physical listening (including vocal singing and isolated bass as available), licensed Pro-L 2 reference if available, physical device/multi-hour soak, independent-clock metering and final combined reliability build remain open. Core zero added samples, sample ceiling, exact host measurement parity, sanitizers and resource/performance tests remain intact. NOT YET.
