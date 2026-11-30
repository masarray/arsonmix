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
- [Current candidate run](https://github.com/masarray/arsonmix/actions/runs/46383837519): exact production candidate 424ecf9271d8aa4e1d382092dcfc7d241db80512. Correct canonical spatial flags, factory stage and independent allowlist/PE/resource verification. Native and standalone jobs pass; actual Chromium four suites pass. Full Windows 131/131 CTest and 313/313 Node PASS; package guard and independent PE/resource/legal verification PASS. [Integrated Windows private candidate](https://github.com/masarray/arsonmix/actions/runs/46383837519/artifacts/15363106204), 36,330,238 bytes. EXE SHA256 `9b368e517d51affffbd2b1db987c07f311c84254ee136eb2b82ac152bb027f2c`; Actions ZIP digest `7216e3c0950421afce15995d17fb04fe473f11f2da8716d00bc37c3304aaa3b0`. All five jobs succeeded. No production source changes between this candidate and the subsequent test/evidence commits.
- [Compatibility rehearsal](https://github.com/masarray/arsonmix/actions/runs/46383837626/job/141729133230): feature-only patch (14 production files) clean on pinned reliability 97d60d5c3c84b42df81a15b5d3fc52c39cd9db42, relevant Node contracts pass. Disposable checkout, no branch merge or push. This is not a combined Windows binary qualification.
- [Actual rack and portable preset regression](https://github.com/masarray/arsonmix/actions/runs/46384626292): test-only commit 78fe527f504a7df2dc704eac1aad1680b72de1ce: registry/restore and portable preset store PASS; rack test failed at MOVE because it incorrectly expected instantaneous recovery to ceiling after a deeper GR upstream. New [targeted and combined qualification](https://github.com/masarray/arsonmix/actions/runs/46391776158) on a0d422086fc224f9aacb049f76d3ab902993310e compares exact PCM throughout the retained envelope (including 250 further blocks, no callback heap), detects accidental reset, and compiles/tests feature patch on disposable pinned reliability f77f36c904074585aba5471e2f58490f36cc603f. [Focused Windows rack regression](https://github.com/masarray/arsonmix/actions/runs/46391776158/job/141755720142) now PASS 3/3 (registry/state preparation, portable preset store, actual per-channel FX and safe retirement; 0.22 s). The corrected test confirms exact chronological PCM and retained envelope across MOVE and recovery, without modifying DSP. [Combined Windows qualification](https://github.com/masarray/arsonmix/actions/runs/46391776158/job/141755719839) PASS: actual full mixer compile, 132/132 CTest (108.82 s), 395/395 Node contracts. Limiter input a0d422086fc224f9aacb049f76d3ab902993310e; pinned reliability f77f36c904074585aba5471e2f58490f36cc603f; combined Git tree c244a8451472c7fba01415cfd0df231b8d09431b. Disposable checkout only, not a distributed combined binary. Reliability HEAD subsequently advanced two commits to 54cf7c0b364ee80e6559904d1bbc14ad27492093; changes concern isolated vendor rack restore/state capture in shared host files. No exact-SHA combined qualification of that newer revision is claimed. Retain verified private candidate rather than repeatedly chase a moving parallel branch; reconcile final stable target once before actual integration/merge.

## Same-runner performance baseline (D5)

[Baseline CSV, 72 rows](https://github.com/masarray/arsonmix/actions/runs/46392097364/artifacts/15363996679), source 81b8090da09a477c9e45080ac64d80fa4943f359, AMD EPYC 9V74, GCC 15.2, C++20 -O3, 48 kHz. Same signals, 600 measured callbacks after 50 warm-up, rotating measurement order; audio copies outside timed interval. Core only, not full host/analysis.

| Heavy scenario | Adaptive Limiter p99 µs | Fixed 180 p99 µs | Existing compressor p99 µs |
|---|---:|---:|---:|
| 1 x 128 | 1.042 | 1.201 | 2.184 |
| 1 x 480 | 4.947 | 4.247 | 15.834 |
| 32 x 128 | 40.611 | 39.850 | 76.424 |
| 32 x 480 | 166.630 | 135.132 | 315.082 |

All 1- and 32-instance adaptive scenarios met D5 provisional p99 budget, worst aggregate 1.70746% vs 5%. Actual max wall and thread CPU in CSV; thread clock overhead included in CPU timing. Existing compressor is a performance baseline, not a limiting quality reference. Preserve core unchanged.

## Physical acceptance procedure — existing candidate, no new features

Use the exact integrated artifact above in a fresh portable folder, keep the production Studio workspace separate. Verify BUILD_PROVENANCE.json sourceCommit and EXE SHA256 before launch. Start at low monitor level; preserve explicit STOP/PANIC. Use DIRECT mode with real ASIO/WASAPI supported routes (independent clock currently does not admit native insert editing in the existing host; no new transport or unsupported metering claim).

1. Insert Limiter on input, group/return and MAIN. Confirm actual rack state and editor readback, 0 samples, gain/ceiling/style/manual release, factory and user preset restore, output lock, reset and pin. Bypass/reorder/move/remove, save and reopen Show, restart device and change supported rates. Unaffected routes must continue without global stop, unexpected silence or crackle.
2. Play the linked A/B WAVs at matched loudness. Record verdict per material and GR, pumping, transient impact, low-frequency distortion, vocal clarity, fatigue; note actual reference product configuration if licensed Pro-L 2 comparison available. Do not equate numerical metrics with listening approval.
3. Run multi-hour physical livestream soak on reference device and buffer configuration. Record driver/rate/block size, XRUNs, CPU, latency, sound interruptions, memory, analysis drops and failure/recovery actions. Physical device round-trip latency is distinct from zero additional limiter samples.
4. Use authorized official EBU v5 vectors with published tolerances; retain reference ID, expected/actual readings and validity, not unauthorized media redistribution.

## Remaining acceptance

Official EBU test sequences use is restricted by [EBU terms](https://tech.ebu.ch/files/live/sites/tech/files/shared/testmaterial/use%20of%20EBU%20AUDIO%20test%20sequences.pdf), including limits on business/commercial use and redistribution. No official WAV downloaded, copied or committed without authorization. Existing generated EBU-pattern vectors and independent FFmpeg cross-check are not official corpus conformance. Physical listening (including vocal singing and isolated bass as available), licensed Pro-L 2 reference if available, physical device/multi-hour soak, remain open. Independent-clock native insertion is not supported by the existing host; extending that host is outside this isolated V1 feature scope, and no metering support is claimed there. Core zero added samples, sample ceiling, exact host measurement parity, sanitizers and resource/performance tests remain intact. NOT YET.

Software development disposition: FROZEN PRIVATE CANDIDATE; no new source change or CI rerun justified by the latest qualification. Gate A core/lab/performance evidence retained; Gate B physical sonic acceptance and authorized official reference corpus remain open; Gate C tested integrated package and pinned combined software qualification passed, final moving-target reconciliation and physical FAT remain open. NOT YET; no merge or release authorized.


## Owner UX rejection — 2026-11-30 (supersedes previous freeze disposition)
The integrated artifact at 424ecf9271d8aa4e1d382092dcfc7d241db80512 is retained as historical software evidence, not an accepted product. Owner screenshot and field feedback reject the JUCE editor and require the existing WebGUI + native C++ architecture. Revision 1.3 of the canonical PRD/ARD/TRD records actual code precedents and gain-first visual/interaction acceptance informed by the three supplied reference screenshots. Gate B/C editor acceptance reopened. No DSP changes, build, WebGUI implementation or visual acceptance claimed by this documentation correction. Prior numerical DSP, measurement, performance and regression evidence is retained within its original scope. Next implementation is a single existing-surface WebGUI editor migration and focused real-host/visual qualification, not another DSP rewrite. NOT YET.


## Hardware WebGUI migration — 2026-11-30 (revision 1.4)

Implemented in the isolated Limiter branch; production source 9ceaa109ad263af7929a3ba063bf8d8abef60ab6, additional test-only fix 650756edfee32c380a795a73b5c76d0b0fc92369. LimiterCore.h unchanged. Removed rejected LimiterEditor.h and JUCE-specific editor bindings; no parallel GUI. Existing native C++ settings and processor, single mixer WebView2 surface, instance/lease checked bridge, shared analysis and canonical mixer meter renderer. Black brushed hardware finish, packaged metal knob PNG, LCD filled peak and reduction history using measured callback interval duration. Auto release shows AUTO; output lock and factory/user preset recall use confirmed native state.

- [Assembled Chromium qualification PASS](https://github.com/masarray/arsonmix/actions/runs/46408553647), including 100/125/150% scales, acknowledged controls, float32 gain readback, locked factory and user preset recalls, analysis pin and close; earlier [200-cycle browser lifecycle PASS](https://github.com/masarray/arsonmix/actions/runs/46407314084). [Latest actual rendered screenshots](https://github.com/masarray/arsonmix/actions/runs/46408553647/artifacts/15373832142), inspected, with fixture telemetry explicitly not live PCM. Snapshot handler p99 1.9 ms at all three tested dimensions; not a full frame or native WebView2 benchmark. Earlier failed checkbox fixture expected immediate checked state before native ACK; corrected to click then readback, not a weakened accepted-state assertion.
- [Windows host profile, independent measurement, ASan and UBSan PASS](https://github.com/masarray/arsonmix/actions/runs/46407313947), source 588b70a0b0ed7975a197f8ee0205519fde33f7b5. [Host CSV](https://github.com/masarray/arsonmix/actions/runs/46407313947/artifacts/15372652220): 1,000 FX lease cycles, 200 actual telemetry admission cycles, PCM parity, zero insert/main drops in tested runs. 32 instances selected analysis: p99 90.3 us/128 frames (3.38625%) and 293.4 us/480 (2.934%). 64 instances: 197.7 us/128 (7.41375%) and 573.5 us/480 (5.735%); these are stress observations, not device FAT. Admission plus eight callbacks p99 21.2 us. No new production DSP change after that profile; host control lease/readback adjustments are subject to final build/regression.
- [Exact production-source Windows qualification](https://github.com/masarray/arsonmix/actions/runs/46408108109) still in progress when recorded; Linux profile, standalone and basic Chromium jobs passed. Do not use historical rejected GUI binary as new candidate. Native processor and full mixer artifact are not yet verified at this source. Physical ASIO/WASAPI, actual WebView2 UI/ACK under device load, audible matched A/B and long soak, authorized official reference corpus, final stable reliability target reconciliation and owner acceptance remain open.

Next large milestone: complete native Windows build/regression and deliver new integrated artifact, then physical FAT/sonic acceptance and final stable reconciliation. NOT YET; no merge or release.


## Revision 1.10 closure audit — 2026-11-30

- Qualified production source: `18083e5aa5a993a2c97df2ebf10389ae1b94dc88`. [Chromium PASS](https://github.com/masarray/arsonmix/actions/runs/46436998526), [actual PNGs ZIP](https://github.com/masarray/arsonmix/actions/runs/46436998526/artifacts/15388125429). First Doto attempt failed inherited-font computed-style assertion; scoped correction passed without weakening gate. Real embedded Doto font, shallow keycap geometry, flat preset bar, toggle native fixture ACK/readback, four aligned readouts, stereo ruler bounds, cubic rendering, 200 editor cycles, closed polling and offline graph refresh covered. Actual screenshot reviewed; telemetry is synthetic fixture, not audio or physical WebView2.
- Snapshot handler p50/p99/max in ms: 1366× viewport at DPR 1: 0.3/0.9/1.9; 1000 at 1.25: 0.3/1.3/1.5; 820 at 1.5: 0.3/0.9/1.7. These are handler timings, not Canvas frame/host/audio CPU budget.
- [Previous integrated Windows qualification PASS, all five jobs](https://github.com/masarray/arsonmix/actions/runs/46419817344) at `13c365650e8db41f9f9bedf7565a5c607fcb6458`; [historical private package](https://github.com/masarray/arsonmix/actions/runs/46419817344/artifacts/15381260227). [Exact source comparison](https://github.com/masarray/arsonmix/compare/13c365650e8db41f9f9bedf7565a5c607fcb6458...18083e5aa5a993a2c97df2ebf10389ae1b94dc88) shows no C++/DSP/host changes; editor, font resources, assembly, tests and PRD only. Prior native test evidence retained; historical executable does NOT contain final Doto UI. Latest exact source candidate [run 46436998234](https://github.com/masarray/arsonmix/actions/runs/46436998234) pending behind earlier [run 46428634894](https://github.com/masarray/arsonmix/actions/runs/46428634894) (standalone/native processor/Linux/Chromium PASS; mixer candidate running at audit). Concurrency is configured to preserve in-flight runs; GitHub superseded intermediate pending runs. No redundant CI requested.
- Scope locked: no new UI/DSP changes pending final package and owner field feedback. Documentation-only audit does not alter production sources or trigger lab/GUI workflows. Physical ASIO/WASAPI and actual WebView2 FAT, matched sonic audition, authorized reference corpus, final reliability reconciliation and owner approval still outstanding. NOT YET; no merge/release.


## Header refinement and combined source reconciliation

Owner-approved visual baseline retained. Isolated local Chromium header geometry fixture passed six viewport/DPI cases before commit; not an assembled build. New assembled smoke assertions guard style group position, power-close gap and close inset. Reliability #1034 HEAD ec0eb45dc90ee5ffa43dfedd5dbb601afd941ce9 integrated only into Limiter development branch; common ancestor 02b5b98d0d3e9711656e14d8f1a90298267d9abc. All six overlapping paths checked by applying exact Limiter patch to ancestor and matching complete Limiter text, then applying to reliability HEAD. One context conflict in Main.cpp resolved by retaining both editor-close operations. Combined source is not yet build/field qualified. No merge to production or release.
