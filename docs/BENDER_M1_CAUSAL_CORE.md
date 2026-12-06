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
