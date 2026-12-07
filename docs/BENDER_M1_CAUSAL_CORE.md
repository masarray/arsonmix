# FLUX M1 — causal cycle resynthesis candidate

Workstream #1107. Audited main: 08ac14bba9efed3276a72853eaeb98173c73e586. This is an isolated mono DSP candidate, NOT an admitted product, JUCE editor, or completed M1 acoustic qualification.

## Ownership and design

One native render owner, no JUCE, UI, worker, thread, external DSP dependency or shared graph change. Parameters is the typed canonical DSP schema; prepare/setParameters/process run under one serialized audio ownership contract (prepare outside live rendering). A future native control port must publish coherent snapshots and ACK; UI ViewModel derives presentation, not DSP truth. No catalog exposure, no changes to accepted FX. Fixed 2048-sample history, 256-point periodic model, bounded decimated lag analysis distributed at six correlations per tick, phase-aligned cycle capture, log-harmonic envelope mapping before resynthesis and independently synthesized aperiodic excitation. A small cycle FFT/IFFT is a model update, not a block-buffered streaming FFT. The actual measured CPU budget justifies evaluating it rather than forbidding every spectral method. Precomputed twiddles, cached log magnitudes, bounded work, sample-clock state, finite guard, smoothed pitch/formant/mix and level continuity. No confidence-driven original PCM fallback. Exact neutral or explicit dry endpoints; non-neutral full wet is synthesized, with bounded deliberate crossfade when the user moves to/from neutral. Formant mapping is a harmonic-envelope approximation, not an exact LPC/pole relocation. Three-band stochastic excitation is preliminary, not a complete phonetic model.

## Reproducible local checks

`g++ -std=c++17 -O3 -Wall -Wextra -Werror -Wno-mismatched-new-delete tests/bender_m1_test.cpp -o /tmp/bender_m1 && /tmp/bender_m1`

GCC 14.2.0 on AMD EPYC 9V74 Linux container. Warning suppression is specifically for GCC's mismatched-new-delete diagnostic on the test harness's replacement new/delete implemented with malloc/free. Production core has no dynamic allocation. Exact tested Git blobs: Core.h a65a3cb6c31a6117a663140c32f35b522fa015be; test 212ef68f789253e8e7cb8cf1221f0d401583d9ab. ASan + UBSan build (-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer) and execution also exited 0, including leak detection. No native Windows or physical tests.

| Local measurement | Result |
|---|---|
| 16 harmonic-tone cases (80/110/220/440 Hz × -12/-7/+3/+12 st) | 16/16 within 15 cents; observed absolute errors 0–2 cents |
| Synthetic 800 Hz envelope proxy at fixed 100 Hz F0 | -12/0/+12 st centroid 413.7/797.7/1524.4 Hz (ideal 400/800/1600); F0 errors -1/-5/0 cents |
| Flatten D3, 44.1/48/88.2/96 kHz | 4/4, observed absolute error <=2 cents |
| Neutral; 127-sample vs whole-buffer partition; initial silence; settled dry after automation | exact equality / PASS |
| Fully wet +7 st, synthetic 200 Hz | original/target amplitude 0.00302 (~-50.4 dB); not proof for every speech or interval |
| Aperiodic noise burst | threshold onset 0.312 ms (0.001 absolute), tail RMS below printed precision |
| Per-instance DSP storage | sizeof(Core)=20,728 bytes (20.24 KiB); fixed arrays, no owned heap |
| Instrumented replacement scalar new | zero calls in measured pitch and flatten render loops; not a universal malloc interposition claim |
| 48 kHz / 64 frames, 750 blocks per pitch case | per-case p99 12.6–39.3 us (0.95–2.95% of 1.333 ms deadline); max observed 240.1 us; shared container timing, not physical hardware qualification |
| Imposed PCM transport offset | 0 samples (no output delay FIFO) |
| First F0 lock at 80/110/220/440 Hz | 28.62 / 21.12 / 10.25 / 6.00 ms; model capture and voiced settling follow lock, so NOT zero effective vocal latency |

All assertions in the local harness passed. This is a targeted subset of the M1 matrix, not complete acoustic admission. Formant centroid is a simple one-envelope oracle, not a measurement of individual formant poles; the target frequency search is local and should be paired with a global pitch oracle on more complex material.

## Connected speech diagnostic (not admission)

Local installed pyannote.audio sample.wav (SHA256 c319b4abca767b124e41432d364fd7df006cb26bb79d09326c487d606a134e6e). No sample or derivative redistributed. Two nonoverlapping-speaker excerpts from its supplied annotations, telephone-quality material. Convert via ffmpeg -ss 10.9 -t 3.3 or -ss 22 -t 3.5, -ar 48000 -ac 1 -f f32le. Render with `/tmp/bender_m1 input.raw output.raw 7 4` and `/tmp/bender_m1 input.raw output.raw -7 -4` respectively. Input raw SHA256 3b57cb7efd2b5b25195e22197c910003116d8af592d378a26b1f96afe41e9520 and e00ff0adc4c62cbdee1e7c5fb58f1c2a89568ae16820292ee30c788911f38e7e. Independent offline normalized autocorrelation at 6 kHz, 40 ms frame / 20 ms hop, lags 8..99, local peak >.8 and >.9 of best, energy >.001, integer lag; counts all credible input frames, output misses included in denominator. Diagnostic only; octave ambiguity and limited resolution acknowledged.

| Excerpt | Target +/-100 cents | Resolved output | Original +/-100 cents | Median abs error on resolved frames |
|---|---:|---:|---:|---:|
| +7 pitch/+4 formant | 90/112 | 96/112 | 0/112 | 23.32 cents |
| -7 pitch/-4 formant | 102/119 | 103/119 | 0/119 | 19.35 cents |

No nonfinite PCM; output peaks .116/.190, RMS .0141/.0253 (inputs .0191/.0264). No original-frequency hits in these two diagnostics is not proof of universal leakage rejection. Envelope correlation (causal 3rd-order bandpass, 10ms RMS windows) in 300–1000/1000–3000/3000–6500 Hz was .939/.863/.839 and .956/.906/.118. The low high-band correlation in the downshift is a warning about timbre/articulation and telephone-source bandwidth, not a validated intelligibility score. No human comparative listening performed, no Waves reference capture available, no claim of equivalence.

## Admission decision

M1 implementation and first objective candidate proof delivered, **M1 acoustic admission NOT complete**. Steady-state pitch and simple formant proxy promising; connected speech median errors exceed the issue's 5-cent target, unresolved frames remain; low-note first-lock and settling are not near-zero effective vocal latency. Need targeted improvement of F0 continuity, voiced/aperiodic articulation and independent formant response, controlled multi-formant/alias/glide tests and practical listening, without raw speech overlay or replacing the canonical architecture. No fake zero-latency claim; no catalog, native host adapter, state/ACK/MVVM editor or FIELD delivery yet. Keep #1107 open. Do not start repeated specialist CI or owner questionnaires, do not reopen other FX. Next meaningful step: address measured low-note lock and mixed-phoneme quality on this isolated branch, then validate against actual PCM and reference when available. Shared source fast gates remain independent of acoustic admission.


## M1c continuation — source-time tracking and mixed excitation (2026-12-06)

Exact base: main 08ac14bba9efed3276a72853eaeb98173c73e586; previous candidate 4c8df662151ca3d4d5be20259d02d6e2f45ad34d. Same PR #1108, no new product branch, no native catalog or changes to shared FX/UI/graph. Preserve FLUX V3.4. The original M1 data above is historical, not current performance.

### Implemented changes
- Adaptive causal short-history acquisition with bounded local lag searches and periodic global reacquisition. Validate new onset peaks against a longer, mean-removed overlap and competing fractional lags; reject misleading partial-cycle correlations. Refine short high-F0 periods in full-rate history. Bound failure counters and use unsigned wrapping sample-clock timestamps.
- Timestamp the source observation midpoint, estimate bounded frequency slope, extrapolate over at most 12 ms of elapsed source time. This is causal prediction, not extra lookahead. Capture the first complete source cycle immediately on lock or refresh on reacquisition, use capture-period frequency for the spectral envelope and use current predicted F0 for excitation phase. Preserve existing phase continuity and bounded envelope normalization.
- Six-band stochastic excitation. Retain low-band voiced/aperiodic amplitude partition and estimate upper-band coherent power using three dedicated short histories. Do not globally mute sibilant/noisy energy during voiced frames. Delayed source is analysis only; noise waveform is newly synthesized. No original PCM overlay, confidence-driven dry fallback, external libraries, heap state or added output delay line. Three lower bands require no period history. Preserve exact neutral/dry and deterministic sample-clock processing. The harmonic-envelope model remains an approximation, and independently synthesized noise is not proof of natural articulation.

### Exact local verification
Core blob 9a9fb92af0fbb4f4db31c254181f64b7166c37ba; C++ test blob 427ba07902828cc1ffb5df65feac0effc888e3a4; optional offline diagnostic c06269f758a86f98ddf83ff4d06bce42e1028546. All byte-matched with locally tested files.
- Same GCC release command as above, exit 0. ASan/UBSan with leak detection, exit 0. No new allocation detected by instrumented scalar operator new during measured render loops; not general allocator interception.
- Stationary pitch 16/16, observed 0–2 cents; formant centroid at -12/0/+12 st: 409.3/797.7/1498.7 Hz, F0 errors 0/-5/0 cents. All 4 sample-rate flatten cases, neutral, partition, settled dry, silence, synthetic transient and leak threshold passed. Fully wet +7 st sine original/target amplitude 0.00391 (~-48.2 dB). The +12 formant proxy is slightly worse than M1 (1524.4 Hz), within the existing 12% test tolerance; no claim of full pole accuracy.
- 84/84 onset cases (65,70,80,110,220,440,900 Hz × four initial phases × 44.1,48,96 kHz). First cycle <35 ms; max startup readback error 92.85 cents; max steady error 23.50 cents over this deliberately adversarial matrix, no octave-scale error. This gate does not mean all cases meet the tighter acoustic target.
- Ground-truth glide and vibrato C++ readback median 8.90 cents, p95 32.07 cents, coverage 100%; existing test plus targeted onset/continuous-state regression, not a broad corpus.
- sizeof(Core) = 45,748 bytes (44.68 KiB) fixed mono state, no owned heap; old 20.24 KiB, budget <=128 KiB. Added analysis histories cost memory but only retain three upper bands, not all six. On measured release pitch loop 48 kHz/64, per-case p99 15.4–27.3 us (1.16–2.05% of deadline), max 1043.8 us. Shared container timings are advisory, previous exploratory runs had scheduler outliers above deadline, not a hard RT proof. Physical Windows ASIO headroom remains unmeasured.
- No imposed output transport delay, still 0 samples; separate model acquisition and 90% voicing readiness are now exposed in Core telemetry. First-cycle measurements below use equal-phase harmonic onset at 48 kHz; the first cycle is not acoustic settling. Candidate 90% voicing readiness for 65/80/110/220/440/900 Hz = 25.875/23.250/18.500/13.125/10.500/8.375 ms.

| Input F0 | Old lock (ms) | New lock (ms) | Old first cycle (ms) | New first cycle (ms) |
|---|---:|---:|---:|---:|
| 65 |36.625|21.750|98.146|21.750|
| 80 |28.625|19.125|41.125|19.125|
| 110|21.125|14.375|30.208|14.375|
| 220|10.250|9.000|14.792|9.000|
| 440|6.000|6.375|8.271|6.375|
| 900|4.125|4.250|5.229|4.250|

### Same-input A/B diagnostics
Run optional `python tests/bender_m1c_diagnostics.py BASELINE_CORE_DIR engine/builtin_fx/bender --speech1 /path/to/excerpt1.raw --speech2 /path/to/excerpt2.raw` with numpy/scipy/GCC locally. The script builds a small probe for each source directory and generates the same deterministic glide, mixed voiced/sibilant and harmonic-onset inputs. Raw optional speech fixtures and hash/extraction provenance are documented in M1 above; no source/derivative audio redistributed. Independent oracle now uses fractional lag interpolation (rather than M1's integer-lag oracle), so compare both versions within THIS rerun, not across different oracles. Speech coverage includes unresolved frames; median/p95 only resolved frames. Glide PCM oracle uses bandpass and analytic phase on known synthesized fundamental, same fixed sample time, not core readback.

| Measurement | Old | M1c |
|---|---:|---:|
| Glide readback median/p95, cents |21.51/51.98|8.90/32.06|
| Glide output median/p95, cents |15.80/42.02|5.17/15.25|
| Mixed 5–8 kHz noise pulse output RMS |0.01315|0.01719|
| Mixed 5–8 kHz off-pulse RMS |0.0000374|0.0001328|
| Mixed HF pulse/off contrast |50.92 dB|42.24 dB|

The noise pulse is +2.33 dB stronger but off-pulse noise is also higher (~11 dB); not an unconditional fidelity win. Contrast remains 42 dB on this controlled input. No human phoneme/intelligibility listening verified.

| Speech | Old resolved/input | New resolved/input | Old ±100c hits | New ±100c hits | Old median/p95 cents | New median/p95 cents |
|---|---:|---:|---:|---:|---:|---:|
| +7/+4 |98/113|93/113|93|91|10.72/59.75|5.30/25.67|
| -7/-4 |105/121|98/121|103|98|8.94/49.60|3.11/13.15|

Original-frequency ±100c hits 0 in both versions on both excerpts. This does not prove no leakage at every instant. Three-band 10ms envelope correlation (300–1000 / 1000–3000 / 3000–6500 Hz): upshift .939/.863/.839 -> .944/.903/.892; downshift .956/.906/.118 -> .960/.824/.328. Upper band downshift improved, middle band and resolved coverage regressed. Correlation is not an intelligibility score and cannot determine whether the requested formant shift sounds good.

### Admission
M1c measured implementation and targeted regressions delivered. **Full acoustic admission remains open.** Glide PCM nearly reaches 5/15 cents but not quite, upshift connected speech p95 and coverage miss target, high-band reconstruction remains approximate, low-register initial settling exceeds 10 ms and there are no Waves comparative captures or listening. Do not use the 0 transport result as effective zero latency. Do not silently relax thresholds, conceal coverage regression, or reintroduce raw-voice leakage. No new native processor/GUI/host, FIELD build, physical FAT or full qualification. Keep draft PR #1108 and #1107 workstream; further changes should be targeted to actual connected-phoneme quality and acquisition rather than another architecture restart. No new expensive Windows/Chromium dispatch. Source integration and product admission remain separate. 


## M1c continuation — connected-phoneme continuity (2026-12-06)

Source baseline 36cdee8f095e256ee9b7e2d144c5c589d1766430. Main advanced during testing from 08ac14bba9efed3276a72853eaeb98173c73e586 to aeb4fa639f9581f7307ab427edc458909e6ae93d; audited both parallel commits, limited to OPTIC native core, tests and documentation. AGENTS.md unchanged, no Bender overlap. Reconciled against the new main tree with the previous PR head and current main as parents; preserves parallel changes. Same PR #1108 / issue #1107, no shared graph, accepted FX, native catalog/GUI or dependencies changed by Bender. Approved FLUX V3.4 preserved.

### Root cause and selected change
Cold-style reacquisition can average a returning vowel with a preceding consonant and miss the onset even when its recent periodic overlap is reliable. Warm reacquisition, limited to 160 ms from the last accepted observation, now validates a shorter recent overlap (at least 24 decimated ticks or one period, constrained by available history); its slightly lower snapshot/overlap thresholds retain competing half/three-quarter-period rejection. Cold onset retains original verification. No old F0 forced onto a new vowel. Separately, an independent detector-rate periodicity observation supports a bounded synthesis bridge up to 25 ms after last accepted lock, then falls back to aperiodic synthesis; it does not grant tracker confidence or introduce original PCM. The envelope release still has its existing time constant, so 25 ms is the evidence bridge limit, not a hard wet tone stop. Smoothstep cycle interpolation over 1.5 ms replaces 3 ms linear interpolation; collapse of in-flight fades uses the identical weight. Band-energy salience suppresses weak upper-band residual noise without suppressing substantial fricative energy. Slightly less fixed coherence at the middle-to-upper transition permits independent aperiodic synthesis. These are heuristic causal refinements, not a full phonetic model. Exploratory aggressive model refresh, unconstrained threshold reduction and alternative phase alignment were rejected when octave errors or speech diagnostics regressed. No raw source overlay.

### Exact local verification
Core blob acb91035bc75bc349bd887d4c14e774334afb964; test blob ab51e76e29f210e8e7a8a11e6262c2b88b9997de. Both match local tested bytes. Existing optional A/B script unchanged (c06269f758a86f98ddf83ff4d06bce42e1028546); identical source speech fixture hashes as M1. GCC optimized build using documented command, exit 0; ASan/UBSan with leak detection, exit 0. No observed scalar new calls in instrumented render loops. Fixed state 45,772 bytes (44.70 KiB), +24 bytes; no additional history or owned heap. Measured per-case p99 15.9–37.6 us at 48k/64 (1.19–2.82% of 1.333 ms deadline), max 224.7 us in final release run. Shared Linux container timing is advisory; an earlier run had p99 76.1 us in one case, so not hard RT or physical Windows qualification. Still 0 imposed transport samples, not zero perceptual latency.
- 16/16 stationary pitch cases, errors 0–2 cents; formant centroid 409.4/797.7/1497.9 Hz for -12/0/+12; flatten at 4 sample rates; neutral/dry/partition/silence/aperiodic onset and existing leakage test pass. +7 tone original/target amplitude 0.00391.
- 84/84 original phased onset cases; first-cycle lock unchanged at 65/80/110/220/440/900 Hz (21.75/19.125/14.375/9/6.375/4.25 ms); no claim of improved cold acquisition. Ground-truth glide readback unchanged; output median/p95 5.174/15.252 -> 5.161/15.255 cents.
- New 36-case re-entry regression: 180 Hz harmonic vowel followed by 20 or 60 ms differentiated noise, or 180 ms silence, then a new 80/150/220/440 Hz vowel at 44.1/48/96 kHz. First correct tracking defined as start of at least 4 ms continuous readback within 50 cents. Require <35 ms, >98% late correct coverage, zero >300-cent wrong readbacks from 35 ms onward and Hann-weighted wet output target amplitude with original/target <.05 after 70 ms. Same-condition local baseline probe 36/36 pass, mean/worst 21.48/33.99 ms; candidate integrated regression 36/36, 19.16/32.90 ms, zero late wrong samples. Does not exclude transient wrong readbacks during initial reacquisition or prove universal leakage rejection. Hann weighting avoids finite-window spectral sidelobes being confused with leakage. No historical thresholds removed.
- Mixed synthetic voiced/sibilant (same optional diagnostic) 5–8 kHz pulse/off RMS .01718988/.00013280 -> .01759827/.00010771. Contrast 42.24 -> 44.26 dB. Off-pulse noise lower, pulse energy slightly higher. This is an objective proxy, not verified listening.

### Same-input speech A/B (same fractional-lag oracle, not cross-oracle comparisons)

| Metric | Previous M1c | Connected-phoneme revision |
|---|---:|---:|
| Upshift resolved / input |93/113|98/113|
| Upshift ±100c hits |91/113|97/113|
| Upshift median / p95 absolute cents |5.30/25.67|5.05/21.66|
| Downshift resolved / input |98/121|99/121|
| Downshift ±100c hits |98/121|99/121|
| Downshift median / p95 absolute cents |3.11/13.15|2.52/13.24|
| Original ±100c hits, both excerpts |0|0|
| Upshift envelope correlations (low/mid/high) |.944/.903/.892|.950/.914/.922|
| Downshift envelope correlations (low/mid/high) |.960/.824/.328|.962/.864/.397|

The upshift coverage regression from earliest M1 (98 resolved/113) is recovered; downshift remains below earliest M1 (105 resolved/121). Downshift p95 slightly worsens while median improves. All evidence is from controlled synthetic signals and two short speech excerpts, no actual Waves reference or human comparative listening. Upper-band envelope response remains limited; its correlation is not an intelligibility or perceptual similarity score. Full acoustic admission remains open; cold low-note readiness and dynamic/upshift error targets still miss desired thresholds. Do not claim product-ready, fully completed acoustic milestone, or zero effective latency. Continue same isolated workstream; no native registration, Windows/FIELD or FAT performed in this milestone.


## M1c continuation / M2 native candidate (2026-12-06)

Base main audited: `aeb4fa639f9581f7307ab427edc458909e6ae93d`; prior PR #1108 head `4e81c5e9566dfff11ee2c5d182d65ebba3fead13`. Continued existing branch, no parallel replacement. Selective full-rate fractional-lag refinement uses only existing causal history, with support bounded to H-2 and gated on coherent moving F0. No enlarged DSP state, no extra FIFO or raw wet overlay. Rejected alternatives that worsened connected speech.

### Exact local evidence
GCC C++20 release M1 regression: 16/16 stationary pitch, 84/84 phased onset, 36/36 reentry; 3/3 formant proxy, 4/4 sample-rate flatten, allocation and identity/partition checks PASS. Pitch/contract failures 0. A/B against previous PR head using same diagnostic inputs:

| Output metric | Previous | Revised |
|---|---:|---:|
| Glide median absolute error (cents) | 5.1605 | 4.4931 |
| Glide p95 (cents) | 15.255 | 13.219 |
| Speech1 +7/+4 median / p95 (cents) | 5.0537 / 21.662 | 4.2631 / 20.3847 |
| Speech2 -7/-4 median / p95 (cents) | 2.5211 / 13.238 | 2.9212 / 10.486 |
| Speech1 target / resolved / total | 97 / 98 / 113 | 97 / 98 / 113 |
| Speech2 target / resolved / total | 99 / 99 / 121 | 99 / 99 / 121 |
| Downshift HF envelope correlation | .397 | .378 |
| Synthetic mixed HF contrast (dB) | 44.264 | 44.220 |

No original F0 hits in these speech excerpts, not proof of no leakage on every input. First-cycle acquisition unchanged at 65/80/110/220/440/900 Hz: 21.75/19.125/14.375/9/6.375/4.25 ms. Imposed transport latency 0 samples is not effective acoustic zero latency. Original core state 44.70 KiB unchanged; timing in final Linux run p99 15.9–59.5 us, maximum 499.2 us at 48k/64, advisory not Windows ASIO proof. Upshift p95 still above 15 cents, downshift median and HF envelope slightly worse; formant proxy is not perceptual proof. No comparative listening/Waves capture available. Do not claim full acoustic admission.

New headless native model/viewmodel/render test PASS in release and ASan/UBSan with leak detection: state encode/decode and invalid-state preservation, canonical mailbox ACK, linked pitch/formant limits, anchored fine gesture, A/B, neutral and dry stereo identity, fully wet coherent stereo, all four modulation sources change actual PCM, block partition and telemetry invariance. Stereo wet is a single reconstructed mid voice, not two independently pitched channels; explicit dry mix retains original side. Synthetic original/target .004942 and side/target .021976. Native core 46,824 bytes (45.73 KiB), no owned heap, zero instrumented scalar-new calls in render; full native timing and actual host audio remain to verify.

Reproduce from repository root:
```sh
g++ -std=c++20 -O3 tests/bender_m1_test.cpp -o /tmp/bender_m1 && /tmp/bender_m1
g++ -std=c++20 -O3 -Wall -Wextra -Werror -Wno-mismatched-new-delete tests/bender_native_core_test.cpp -o /tmp/bender_native && /tmp/bender_native
g++ -std=c++20 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer tests/bender_native_core_test.cpp -o /tmp/bender_native_san && ASAN_OPTIONS=detect_leaks=1 /tmp/bender_native_san
```

### Native internal FX source handoff
Stable ID `armix.builtin.bender.v1`. Explicit private opt-in `-DARMIX_NATIVE_BENDER_CANDIDATE=ON`, default OFF, not auto-enabled in unrelated FIELD builds or public releases. Existing native factory, retained insert, realtime control, sealed state restore, continuous bypass and native/routed power lease path reused. One coherent canonical control snapshot (FLX1 296 bytes), 32-sample modulation quantum, no extra thread/device/graph owner. Four sources M1/M2 (LFO/SEQ), AM, PT route directly to Pitch/Formant/Mix. Source cross-modulation, host BPM binding, exact Waves motion law, persistent user presets and persistent A/B are not admitted; current sync uses manual BPM, A/B editor-local, eight original factory presets. These are explicit remaining feature limits.

GUI source uses the approved [compact](https://www.figma.com/design/6QaLgLmQtMwZcwmbKP4G3L?node-id=24-79) and [expanded](https://www.figma.com/design/6QaLgLmQtMwZcwmbKP4G3L?node-id=25-79) V3.4 coordinate system (1802x832/1321, native logical 901x416/661). Thirteen original independent PNG exports from Figma, not a flattened full-window screenshot: compact body 24:80; expanded rail 25:84; motion body 25:185; compact controls atlas 24:86; motion controls atlas 25:186; pitch/formant/fine/mix caps 24:125/130/135/140; corresponding shadows 27:79/81/83/85. Shared immutable decoded artwork; native sprites, dynamic pointers, numeric readback, 30Hz visible-only audio telemetry and native expansion. No WebView. Some baked atlas labels/state lighting are overlaid by live labels and need final screenshot comparison; actual native visual fidelity is **not yet verified**.

### Native smoke admission remains open
Added `tests/bender_native` for actual JUCE editor -> retained FxInstance -> PCM, ACK, state, expansion/collapse, bypass and reopen. Local environment lacks JUCE; native compilation and smoke are NOT RUN, no fabricated PASS. Run with the existing checked-out JUCE source:
```sh
cmake -S tests/bender_native -B build/bender-native -DJUCE_ROOT=/path/to/JUCE -DCMAKE_BUILD_TYPE=Release
cmake --build build/bender-native --config Release
ctest --test-dir build/bender-native -C Release --output-on-failure
```
Then validate actual native editor screenshot/interaction, host integration, exact-head FAST checks and private audition before admission. No Windows/FIELD/installer or physical qualification produced in this milestone. Keep draft and keep production/default inventory unchanged; no further acoustic research loop should block independent native source validation. 


## P0 field-reported crackle — source-fidelity correction (2026-12-07)

Owner reports audible noise/crackle in the Windows FIELD build. Prior fast
and pitch/contract PASS cannot establish audible fidelity. On exact tested
candidate b16316e, Core::noiseSample synthesizes six independently filtered
pseudo-random excitation streams, driven by source band energies. This is
a confirmed structural source of synthetic noise; it is not proof that all
field crackle originates there (host XRUNs and cycle reconstruction still
require exclusion). The reported issue is a release blocker for FLUX.

Public reference: [Waves Vocal Bender](https://www.waves.com/plugins/vocal-bender)
is realtime monophonic pitch/formant manipulation, not intended to replace
all unpitched articulation with artificial excitation. [Computer Music review](https://www.musicradar.com/reviews/waves-vocal-bender)
describes smooth, creative manipulation; [Sound On Sound](https://www.soundonsound.com/reviews/waves-vocal-bender)
notes extreme effects can be cartoon-like. [Charpentier and Moulines, 1989](https://www.isca-archive.org/eurospeech_1989/charpentier89_eurospeech.html)
describes pitch-synchronous waveform modification for speech. These sources
do not establish Waves' proprietary algorithm or bit-exact equivalence.

Replace stochastic excitation with causal source-derived aperiodic residual:
complementary split, fractional-period projection of upper source harmonics,
smooth low-frequency articulation admission and no independent RNG. Keep
the existing pitch/formant cycle model and canonical FLX1 state, no extra
delay, thread or heap. Reduce residual history from three rings to one.
This is a candidate correction, not an accepted sound or guaranteed no
voiced source leakage; measure steady and transition leakage, compare
real connected speech, plosives, breath, singing, vibrato, extremes and
formant-only with an actual licensed Waves reference, using the same input,
gain, sample rate, settings and host. Confirm isolated render vs live host
and measure XRUNs. Do not mask the defect with noise reduction or lowpass.

New scoped CI compiles actual Core and NativeCore tests, including source
waveform correlation (>0.90), gain (0.65–1.15) and post-burst tail (<0.002)
for high-frequency aperiodic inputs at 44.1/48/96 kHz and -12/+7/+12 st.
These are explicit engineering guardrails, not a Waves equivalence score.
Retain existing pitch/flatten/formant/reentry/dry/leakage/allocation/state
regressions. Keep PR draft until a usable corrected candidate is verified;
no GUI redesign or unrelated FX changes. FIELD source admission remains
separate from perceptual qualification.


### Scoped acoustic correction evidence (2026-12-07)

Actual compiled C++20 result: [run 47700856857](https://github.com/masarray/arsonmix/actions/runs/47700856857),
head `57e80d42455863e103b58afb0317a98f7d44ce62`, tested merge
`83112dd94201d0aea2f22d30cc18f316c9f8d354`. The first source-residual
revision passed nine isolated articulation cases but failed the existing
native stereo original/side rejection. Corrected with a complementary
two-stage high-pass split and sample-smoothed period projection; no
threshold was weakened.

- Aperiodic source waveform correlation 0.99999–1.00000, gain 0.92388–1.00000,
  zero displayed post-burst tail RMS; nine of nine (three sample rates,
  three pitch shifts).
- Mixed voiced + injected articulation: high-band increment correlation
  0.77246, gain 0.97536. This is a controlled synthetic test, not a human
  vocal similarity score.
- Existing pitch/formant/flatten/neutral/dry/partition/onset/reentry and
  four-source native PCM contracts pass, including 84/84 onsets, 36/36
  reentries, original/target 0.007971 and side/target 0.019406 in the
  native stereo test (both below 0.03), zero instrumented allocations.
- NativeCore fixed storage 46,824 -> 30,024 bytes (35.9% smaller);
  Core 28,972 bytes, no new imposed transport delay or thread.
- Source aperiodic preservation is intentional; the periodic source
  rejection contract remains. No general proof of zero source leakage.
  The single-cycle periodic reconstruction is still a potential source
  of audible artifacts with rapidly changing or noisy real speech.

Reconciled the existing branch with the exact current main
`2e6956a1915e92a522a3a4e0f5e26be06acb98fe` via GitHub's tested merge tree, preserving concurrent
OPTIC / Dynamic EQ changes. The correction does not change any shared
audio-device or mixer behavior, other FX, approved GUI, preset state
or user parameter semantics. Real vocal listening, native runtime and
direct Waves reference render remain open. No bit-exact equivalence
claim, no production admission.

For reference admission, render identical dry monophonic male/female
speech and singing (breathy, consonant-heavy, low F0, slides, vibrato)
at identical gain/rate and settings through the licensed Waves
Vocal Bender and FLUX, including pitch-only and formant-only
0/±3/±7/±12 st, combined shifts, Flatten, wet/dry, modulation.
Capture isolated renders and live-host XRUN/PCM diagnostics separately;
inspect waveform discontinuities, leakage, spectral envelope, pitch
coverage, consonant transients and level-matched blind listening.
A full wet pitch-only output must not add independent synthetic noise.
Reference comparison is perceptual/functional, not a claim about
Waves' proprietary implementation.


## Waveform continuity and repeatable perceptual comparison

The single-period waveform cut previously could join mismatched endpoints;
the existing local +/-1/8 period alignment also had no recovery for larger
phase-origin changes. Candidate: smooth quarter-cycle overlap with the
adjacent real source period when bounded history supports it, plus a
confidence-triggered bounded full-cycle alignment fallback. Preserve source
residual, pitch/formant controls and state; no added ring, worker or FIFO.
The public reference remains Waves Vocal Bender's monophonic pitch/formant
processing (https://www.waves.com/plugins/vocal-bender) and the published
pitch-synchronous waveform literature
(https://www.fon.hum.uva.nl/praat/manual/overlap-add.html,
https://doi.org/10.3390/app6110368). This does not claim their proprietary
implementation is known.

The scoped lane now exports a listening pack for two pinned, hash-verified
LibriSpeech-derived clips (CC BY 4.0) with dry, prior FLUX and candidate
renders for pitch-only, formant-only, moderate and octave combined shifts,
and neutral. Metrics include voiced coverage, target hits, pitch error,
peak/RMS and envelope correlation. Missing input pitch remains visible;
these proxies are not a listening score. Run locally with
`python tests/bender_audition.py --out audition --input my-vocal.wav`
(g++, numpy, scipy, ffmpeg). The corpus step is advisory to core CI;
an unavailable corpus is not an acoustic PASS. Listen to the actual WAVs
and render the same dry source through licensed Waves before asserting
perceptual parity. Preserve approved Figma V3.4 and WebView mixer.


## Natural reconstruction comparison (2026-12-07)

Do not replace the realtime core on unverified spectral intuition. Compare the
same dry source, gain, pitch setting and causal detector trajectory with a
centered, adaptive source-epoch TD-PSOLA reference (pitch-only). The offline
comparator is not the proprietary Waves algorithm, has future-sample support
and may preserve dry voice during tracker misses. Coverage is reported, not
hidden. No runtime DSP, editor, state, memory or callback change.

The previous audition failed because Python selected an unsupported SciPy
source build; its advisory step obscured the failure. Use Python 3.12 and
binary wheels only, with a non-advisory scoped audition. Measure active
RMS ratio, five-band energy, derivative p99 and pitch coverage/errors.
The pitch oracle's limited range makes octave extremes descriptive only.
The dry fixture hash is recorded; local licensed Waves renders can be
imported with --waves-dir (same stem, pitch/formant, mono 48 kHz, exact
sample count, no post-normalization). Direct perceptual admission still
requires same-input listening and realtime validation. References:
https://praat.org/manual/overlap-add.html and
https://speechprocessingbook.aalto.fi/representations/pitch-synchoronous-overlap-add-psola/
and https://www.waves.com/plugins/vocal-bender.

Audition WAV decode and polyphase resampling use scipy directly; no FFmpeg runtime needed. The earlier a37c8fe baseline retains the pre-continuity version for a useful third comparison, rather than rendering the same core twice.


## M3c/M3d natural reconstruction candidate — 2026-12-07

M3c exact baseline comparison: run 47716248914 artifact 16014769883, 52
renders, two real speech excerpts. Existing causal FLUX versus offline
TD-PSOLA: +/-7 target hits 356/548 versus 333/548; +12 217/274 versus
183/274; -12 117/274 versus 3/274. The restricted oracle range and
unvoiced/dry fallback mean these are proxies, not absolute pitch scores.
PSOLA envelope correlation is higher, but octave-down pitch integrity and
future support are not acceptable for wholesale realtime replacement.
Retain causal synthesis. Address the mismatched source-energy reference
during a cycle transition and one-sided amplitude limiting: crossfade
source-energy references with the waveform and allow bounded +2.6 dB
correction only under current periodicity evidence. Use the existing smoothed source-energy envelope and coherent cycle fade
without cascading an asymmetric gain follower. No new audio buffers, no
extra detector, no dry voice injection, no state/GUI change. Re-run exact
previous-core versus candidate on the same fixtures, report active dropout
fraction and connected vowel dynamics. This is a candidate, not proof of
Waves perceptual parity. Licensed same-input reference and human
listening remain absent.

First M3d A/B (3859174, run 47717510239) passed synthetic/native
contracts, but the additional asymmetric follower was rejected:
mean active RMS ratio .82131 -> .76095, dropout .19123 -> .19343,
target hits 1797 -> 1788, envelope correlation .85537 -> .86042.
Remove that redundant follower; source energy and model fade are already
continuous. The revised candidate is compared against the same 559b19b
baseline, not the rejected intermediate variant.

Second M3d A/B (097badf, run 47717674207) passed all synthetic/native
checks and restored mean RMS ratio .82131 -> .85088 with dropout
.19123 -> .19094, but target hits declined 1797 -> 1742 and mean
envelope correlation .85537 -> .85378. Do not admit based on level alone.
The independently shifted carrier must not be multiplied by source-period
energy ripple. Test a symmetric gain correction using existing coefficient
(no rectification into attenuation) with a downward limit only on lost
voicing or near silence. Added targeted stationary-carrier sideband
regression. Retain same 559b19b real-source baseline. No new audio delay
or buffers.


## Physical rejection — connected vocal continuity (2026-12-07)

Owner reports poor, interrupted voice. Exact tested binary not confirmed;
ea3ede1 FIELD was still building when the report was received. The prior
synthetic green and modest A/B improvement do not establish listening
admission. Reject M3d acoustic parity. Focus on tracker dropout rather than
another output gain tweak: prior verification used 2ab/(aa+bb), which
rejects otherwise periodic cycles when vocal amplitude changes. Use
gain-normalized periodic similarity with bounded 4:1 RMS support, retain
partial-lag rejection and stricter cold versus warm acquisition. Extend
the evidence-backed bridge only to 40 ms, refresh its model only with
strong current period evidence, and never inject raw voiced PCM.
No new storage buffers or UI/state change. Add connected dynamic phoneme
test and report dry-voiced attenuation/gap lengths and tracker-correct
frames separately from total active RMS. Compare directly to ea3ede1.
Physical listening remains required.

Initial c4d780c regression: 83/84 onset, false startup lock 70 Hz @44.1 kHz phase 1.6 (335.89 cents); 36/36 reentry, mean 17.85 ms, worst 29.07 ms; all six new connected phoneme cases 100% correct lock and zero heavily attenuated frames. Restore original strict cold peak and equal-energy overlap verification; preserve normalized warm verification and evidence bridge. Cache the independent dry pitch oracle once per clip. Do not waive the onset gate.


## Physical re-rejection / Warm Vocal architecture audit — 2026-12-07

Screenshot: Warm Vocal, base pitch 0, formant -1.5, mix 100%, broken
pitch contour. Factory Warm Vocal has M1 disabled and zero routes; lit
artwork is not proof of modulation. Exact tested build not encoded in
screenshot. Prior FIELD 37c8f1b was successfully produced (47718903741,
artifact 16015804482). Owner rejects sound continuity.

Confirmed source defects:
- Core transforms on any nonzero formant, including pitch=0, resynthesizes
  periodic waveform and gates it by F0 confidence. Cold or uncertain voiced
  sections are attenuated even though no pitch change is requested.
- NativeCore rejected valid callbacks larger than prepare hint, and
  BenderProcessor clears rejected buffers. JUCE explicitly permits actual
  block size to exceed this hint. Sample-wise core does not allocate by
  block size: remove artificial upper render guard and hint minimum/maximum.
  Preserve valid-state, pointer and format checks. Test exact Warm Vocal
  with prepare hints 1 and 64, render sizes 7 and 1024, bit-exact partition.
- Prior A/B omitted 0/-1.5. At 0/-7, 37c8f1b real speech hit counts
  56/79 and 170/195, despite neutral exact identity. This is not acceptable
  evidence of formant-only pitch preservation. Add exact preset.

Architecture direction: no additional voiced gating compensation. For
pitch=0, transform original excitation with a bounded time-varying
spectral-envelope ratio; F0 estimation is telemetry/analysis, not audio
admission. An isolated causal LPC/minimum-phase FIR comparator is included
in tests/bender_formant_lab.cpp (not linked to product). It retains the
original waveform, bounded filter coefficients, fixed history, no future
samples and no input lock dependency. Compare actual pitch continuity,
voiced attenuation, RMS, envelope and synthetic resonance displacement;
identity or continuity alone cannot admit an ineffective formant filter.
If successful, integrate using existing history/scratch and quantify
transition between neutral/formant-only/shifted modes, sample-rate
behavior and callback timing. For nonzero pitch, replace the single-cycle
model only after source-preserving streaming excitation/epoch overlap
comparison; allow a measured small latency if necessary. No extra product
features or GUI changes. Perceptual parity remains same-input licensed
Waves reference plus blind listening, not inferred from vendor claims.

References: https://www.waves.com/plugins/vocal-bender ;
https://docs.juce.com/master/classjuce_1_1AudioProcessor.html ;
https://speechprocessingbook.aalto.fi/representations/linear-prediction/ ;
https://www.dsprelated.com/freebooks/sasp/Minimum_Phase_Filter_Design.html ;
https://doi.org/10.3390/app6110368 ;
https://www.itu.int/rec/R-REC-BS.1534/en .


## M4d private FIELD candidate — source-preserving formant path

Promote the measured LPC/minimum-phase FIR comparator into a single
SourceFormant.h implementation. It uses the Core history ring directly;
no second audio buffer, no allocation, no lock or imposed transport delay.
Warm Vocal and pitch-neutral formant moves through +/-7 use filtered
original excitation, independent of pitch confidence. For larger moves
retain the previous qualified spectral synthesis only under strong
periodicity evidence and crossfade to continuous source-filtered PCM
otherwise. This is deliberately a transitional hybrid, NOT completed
full-range source-only fidelity; the isolated filter still under-shifts
extreme vowels. Keep the original +/-12 synthetic gate unchanged, and
benchmark both endpoints on real speech. No change to nonzero-pitch,
flatten, state, assets or controls. Coefficient transition is continuous,
including silence; neutral is bit-exact via existing mix. Warm Vocal
real-speech gate requires zero >=20 ms voiced gaps, <=1% active attenuation
and >=95% aggregate pitch target hits on the pinned corpus. Added 16
connected-phoneme cases at all supported sample rates. Physical and
licensed Waves listening still required. No redundant FIELD build.

M4d ab41ae0 scoped regression 47747068348: all 16 new source-filter continuity cases passed, zero heavy attenuation frames; +/-12 legacy centroid regression failed (552.7/1220.9 Hz versus 400/1600 Hz) because confidence-driven mode selection kept mixing in source-filter output. Reject confidence-dependent switching. Use deterministic formant-depth transition: source-filter through +/-7, legacy at +/-12, smoothly interpolated between. This is a deliberately partial range FIELD candidate, not completion of M4c. The old extreme gate remains unmodified. No claims of continuity at extreme settings. Native and real speech must pass before FIELD.


## Upper-register chorus report / V3.5 physical button states (2026-12-07)

Owner reports chorus breakup, verse normal, screenshot Custom P+2.77,
F+3.77, MIX30%, D5 readout, LINK lit. D5 (587.33 Hz) is within the 65–900
Hz detector range; expected shifted fundamental ~689 Hz. Do not infer
actual F0 trajectory or exact binary from screenshot. Source-only formant
path does not apply to nonzero pitch. At 8k detector rate D5 has only ~14
samples per period; full-rate warm refinement now uses gain-invariant
period similarity. Upper-register rebuilds (>500 Hz) are limited to a
3 ms cadence except acquisition/refresh, because the 1.5 ms crossfade
was repeatedly reset at high F0. No wider tracking-range claim or
single-cycle parity claim. A/B known-F0 chorus diagnostic compares the
exact previous FIELD source at three rates, 587 Hz vibrato, moving
upper register and near-ceiling notes, exact screenshot controls at
100% and 30% wet (extract wet contribution independently). This is a
diagnostic, not proof of acoustic acceptance.

V3.5 replaces black dimming / colored rounded rectangle state overlays
with twelve complete transparent physical SVGs (six families x two
states), placed at identical geometry with immutable rasterized UI
cache. All eleven illuminated controls use shared pairs and canonical
readback. Plate cleanup removes stale baked switch-light residues with
localized texture interpolation. Original chassis, caps, geometry,
state, nonilluminated LCD controls remain. Figma assembled V3.5 65:314,
asset sheet 65:79; earlier recolor study is archived, V3.4 retained.
Native screenshot and visual/physical acceptance still required.
