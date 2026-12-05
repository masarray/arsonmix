# M3 — Creative Vocal DSP contract

## References and scope

- Antares EFX+ pitch controls and motion generator: https://www.antarestech.com/documentation/auto-tune-efx-plus/pitch-correction-controls and https://www.antarestech.com/documentation/auto-tune-efx-plus/motion-pattern-generator.
- YIN: de Cheveigné & Kawahara (2002), doi:10.1121/1.1458024. Independent streaming implementation with decimated immutable windows and staged difference calculation.
- TD-PSOLA: Moulines & Charpentier (1990); https://praat.org/manual/overlap-add.html. Reuse existing read-only AGPL project primitive HarmonyPitchSynchronous and LeadRenderSeam. They are engineering candidates, not claimed competitor internals.
- Waves Tune Real-Time advertises pitch-dependent near-zero delay: https://www.waves.com/plugins/waves-tune-real-time. RappSon does NOT claim that performance.
- VocalSet https://zenodo.org/records/1442513 CC BY 4.0; six pinned raw WAV blobs shared with existing Harmonice qualification.

## Implemented

A single prepared C++20 audio owner, no GUI dependency. Mono/stereo input (mid detection/resynthesis, delayed original side); no pitch correction on a purely anti-phase input. Fixed source history and prepared echo buffer. Tune correction with confidence, hysteresis, sustained humanize, pitch mask. Staged YIN at ~8 kHz, source-time observations include unvoiced frames. Shared source with three independent PSOLA voices, not serial pitch shifters. Causal support checks limit ratio and fall back to advancing dry signal. Pitch & Throat uses independent pitch and bounded within-grain resonance scaling (.92–1.08); not a full 50–150% vocal tract estimator. Formant switch toggles an approximation, not a validated formant model. Breath high-frequency enhancement; Duet delayed detuned backing, stereo width; ADAA soft clip Tube; linked stereo compression; bounded fractional feedback delay; bipolar ring modulation Mutate. Existing XY units retained, with semantics above. Pitch FX precede creative rack; one algorithm instance each. Topology changes fade rack to dry before swap; removed effect banks remain canonical.

Motion: manual start, auto voiced onset, MIDI trigger via audio-owner API, sample-clock subdivision, gate as interval duty cycle, loop, fixed 120 BPM when sync off, scale-lock. Play arms generator; host MIDI/tempo mapping is M4. Learn reports pitch-class histogram winner, not automatic key/scale detection. EFX Solo selects a single FX while preserving Tune and Motion. Retune controls time constant with 1 ms minimum; Humanize decreases sustained correction strength. No claim of exact Antares parameter law.

Latency profiles are prepare-time only: 20 ms restricted Live, 32 ms Balanced default, 48 ms Creative. Report fixed delay in samples; no hidden PDC jumps. Low notes and combined shifts may be limited; the shifter supports one octave total shift per voice. Actual usable live latency and singing quality remain listening/host gates. No code executes on production mixer paths.

## Thread model and qualification

Control owner EnginePort is single-writer; bounded seqlock-style atomic words produce coherent snapshots (no audio-side spin, locks, allocation or GUI calls). Audio consumes at block boundaries. Offline setParameters is audio-owner only; prepare/reset non-RT. Host APVTS automation mapping and compound restore still M4. Telemetry audio-owner/offline only. No independent GUI timer reading DSP memory.

Tests: exact stereo bypass delay, measured synthetic F0/creative shift, partition-invariant PCM, sustained humanize, all seven FX, topology removal, sample-clock/MIDI/auto trigger, concurrent snapshot coherence, variable-block automation stress, wall-clock throughput, native GUI-to-PCM bridge. Real corpus: five modes on six pinned sustained-vowel clips, exact 64/257 chunk parity, dry alignment, nonzero residual, voicing, peak/RMS/max-delta metrics, attributed audition WAV. Real corpus is not a rapper phrase test or perceptual proof. ASan/UBSan and native regression remain mandatory. Report all failures and distinguish objective gate from subjective/host admission.

### M3 refinement after real-vocal audit
Initial corpus showed large +7-semitone RMS losses (up to -5.41 dB); near-unity tune stayed within -0.39 dB. Added voiced-only per-voice bounded energy compensation for large shifts, maximum gain 1.65 (+4.35 dB), with independent energy history, warmup, smooth release, and no duet or near-unity compensation. Added prepared-storage and ordinary C++ audio-thread allocation instrumentation plus a noise/voiced/pitch-jump stress fixture. No global loudness normalization or claim of perceptual parity.
