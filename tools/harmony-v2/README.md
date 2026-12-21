# Harmony V2 — isolated native PCM foundation

Harmony V2 owns a fresh catalog identity. Harmonice retains its existing identity,
processor, session format, guide/chord flow, sound, and approved editor. This stage
uses the shared causal pitch-synchronous primitive on a separate instance, rather
than copying the legacy processor or the browser granular preview.

The core takes validated control and voicing snapshots. Call prepare and prepareControls
off the render callback. Provide stable detector F0 to prepareVoicing when a note or
pitch control changes. The PCM path has fixed storage, smoothed wet controls and three
diatonic backing roles. Pitch transposes backing, and Formant applies bounded
epoch-relative waveform dilation. This control is not a vocal-tract model and its
naturalness needs singer A/B. HP, LP, Drive and Widener act on wet PCM; Mix blends the
delayed stereo dry path with wet; Output Gain trims both. PDC is a provisional 40 ms,
selected to support the 65 Hz source floor and .5× backing ratio at every supported rate.

At repository root:

```sh
for test in verify_scale verify_pcm verify_live verify_meter; do
  c++ -std=c++20 -O2 -Wall -Wextra -Werror -Iengine/builtin_fx/harmony_v2 \
    "tools/harmony-v2/$test.cpp" -o "/tmp/arsonmix-$test" &&
    "/tmp/arsonmix-$test" || exit
done
```

The independent JUCE adapter exposes 11 typed parameters, validates versioned state
before restore, generates voicing from live PCM, and reports 40 ms PDC. Its descriptor
uses the existing native prepare/restore registry. The picker flag stays off until
the approved HARMONY editor, retained editor lease and parameter/telemetry binding
are ready. The verified local PCM path covers 32–192 kHz and block partitions.

The audio-owned meter collects four 10 ms peak envelopes from delayed dry PCM
and the three actual synthesized voice stems (before shared wet processing and
mix). A single lock-free 64-bit latest-frame mailbox exposes the completed lanes
to the JUCE message thread. It is a display envelope, not PCM waveform capture or
post-mix metering. Non-finite input samples are replaced with zero before storage.
The editor must smooth this envelope and clear stale presentation on bypass or
lease loss; it must not read renderer internals. No display is enabled yet.

Remaining: JUCE executable runtime and graph/session round trip, approved waveform
editor binding, factory/user preset UX, end-to-end PDC/bypass qualification,
Windows FIELD, vocal A/B and physical CPU/latency.

## Titanium V2 native editor candidate

Original Figma frame TFtmFnyY1ycHSDoBjfDOAc / 3:2 (1040x612), original PNG fills and SVG geometry are stored in assets/fx/harmony-v2; no remote asset URLs at runtime. Static illustration values are excluded from the live controls. The source + third + fifth + lower-third visual labels reflect the actual three-backing DSP, rather than the four illustrative backing values. Formant is a normalized local waveform-dilation control, not calibrated semitones. Smooth envelope model ports the approved 34 ms attack, 145 ms release, 72 ms hold, 83 ms cycle smoothing and 176 samples per path; peak rather than RMS controls amplitude. Output meter is FX output before host bypass; bypass/stop/lease loss clears live display. Existing host owns access, bypass and user preset storage. Factory sounds are unqualified candidates. Full native editor/asset layout, graph/session behavior and Windows/hardware verification remain pending. The FX picker remains hidden until build verification.

Native editor candidate is advertised only when the embedded editor is compiled in. The CTest `HarmonyV2NativeAdapterAndEditor` exercises real JUCE preparation, parameter/preset roundtrip, live ACK, bypass telemetry and editor creation with embedded art. Windows and acoustic qualification remain pending.

## Owner field correction — live pitch and realistic hardware
Visual-only F0 telemetry uses the unused 16 bits of the existing packed ratio mailbox (1/64 Hz). All four envelope lanes have continuous pitch-dependent phase, smoothed pitch density, and exact flat idle after silence; stale/bypassed views reset immediately. This is a stylized pitch/envelope view, not an oscilloscope or MetaPitch proprietary algorithm. Original SonKu brushed steel cap bytes reused (Git blob 7bae3ba396c9c952d7e549e7236bf4ece257d147); original sockets retained, ticks removed, thick inset LED arc, fixed-precision seven-segment readout. ASCII UI symbols avoid MSVC source-encoding ambiguity. Portable tests cover all four moving lanes, octave response, silence and fixed formatting. Existing scoped Windows preset workflow additionally runs the real JUCE editor test and exports four PNG rasters with real PCM telemetry; no extra full application/FAT lane.

### Titanium visual refinement (native raster audit)
Previous Windows rasters (52838f6, artifact 15699150511): active/idle 9767 changed wave-region pixels; adjacent voiced frames 17356; return to idle 0 entire-image differences. Preserve Titanium layout and actual SonKu cap; composite canonical graphite grain on original alpha silhouettes; remove duplicated demo chrome; fixed LCD apertures, clear voice LEDs, single HP/LP passband, edge-faded glow on active stems. Native raster added at parameter extremes and valid simulated host power. No DSP or session schema changes. Benchmark https://docs.slatedigital.com/MetaPitch/MetaPitch.html (visual hierarchy only).

### Titanium V3 symmetric PNG hardware — owner requested redesign
Figma editable reference https://www.figma.com/design/TFtmFnyY1ycHSDoBjfDOAc?node-id=13-64 and static chassis component 13:2. Original V2 remains unchanged. One generated 1536x1024 graphite material fills every metal panel, a baked 1040x612 static PNG with optical glass graticule, fixed LCD wells and filter/meter apertures (blob cc3b5bb3b673aca30652c0b132e27bc6b799bea4). Native runtime preserves the real SonKu brushed steel cap PNG; reference Figma shows original socket imagery, not an actual Windows screenshot. Both large knobs use identical 172x172 bounds on y=107, mirror-centred at x=111/929; all four smaller knobs share y=436, 68x68. Six independent readouts below knobs (128x48 and 86x31); seven-segment values and units remain live. No sample curve, text or controls baked into the chassis. Static asset decoded once, dynamic draw clipped to display; no extra WebView or runtime tiling. Exact geometry invariant plus actual native control-extremes raster checks. DSP, schema and FX routing unchanged by Harmony work. Baseline refreshed from #1034 ad22421bc5e2d11558a752320000394c4903fe67.

## M1 semantic candidate
New sessions default to Harmony, with independent Shift and explicit Legacy modes. Old 48-byte H1 state / 11-property presets decode as Legacy (old backing semantics), new H2 state is 52 bytes. Shift is monophonic wet pitch +/-12 semitones, unvoiced or unsupported grains blend toward time-aligned dry; wet controls apply, Widener disabled. Harmony register transposition octave-folds out-of-range targets rather than muting them; zero roles passes aligned dry. Legacy intentionally retains old behavior. Mode changes fade to aligned dry and back, using frozen old mode state until reset. PDC remains 40 ms. Independent spectral formant accuracy, latency and real singer listening are M2/M3; no MetaPitch acoustic parity claim. See verify_semantic_m1.h (also called by native CTest) and verify_semantic_m1.cpp.

M1 transition hardening: zero-role edit is smoothed to dry, Shift wet lane meters actual fallback/resynthesized stem, actual mode-transition ratios are published, mode selector included in raster coverage. Pure-tone shift gate prevents mistaking an existing second harmonic for an octave-up result. The independent Linux test lane runs all V2 standalone fixtures on exact HEAD, without JUCE or unrelated Harmonice changes.

M1 root-cause correction after CI 47114945473: both Linux and Windows measured only 0.00098 target magnitude at -12 st on a pure tone. Unity-speed epoch repetition can retain the source periodicity at a half ratio. New non-legacy modes explicitly opt into target-period-width grains and ratio-scaled frozen source taps, with generalized whole-grain causal bounds. Legacy retains the old source reads and scheduling. This is pitch correctness first, not independent formant preservation: large shifts can move spectral envelope; acoustic M2 must qualify and improve that behavior. Regression retains the absolute target gate and adds target/source dominance for nonzero shifts, including pure-tone mode transitions.

## Precision Raster V6 — user supplied original artwork
Figma Harmony frame https://www.figma.com/design/TFtmFnyY1ycHSDoBjfDOAc?node-id=25-209; Shift frame node 46:211. Eight uploaded PNGs mounted at original exact pixel coordinates on 1040×612 deck node 25:414; original staging images retained hidden. Chassis export contains only static hardware, empty LCDs, rail and meter recesses; no baked controls, text, waveforms or meter values. Default native build embeds hv6_precision_chassis.png (Git blob 8b848bc422865e372371f527ffbfff5e3d05ec4b), no runtime file IO or texture compositing. Prior V5 asset remains for history; optional original checksum-pinned qualification override remains available. Native controls/parameter IDs, DSP and PDC unchanged. Metal label shadow improves contrast. Figma Inter mock uses typographic LCD values; JUCE continues actual segmented readouts. Windows raster qualification on this new HEAD is required.

## V7 frame-safe layout
Owner feedback: polished chrome contours are protected physical boundaries, not backgrounds for controls. V7 moves the compact knobs and LCDs into horizontal mirrored pairs within the lower interior, moves large labels between knob and LCD, insets the header, removes GUI output meter and footer (DSP telemetry/output gain unchanged), and replaces bypass text with an accessible header power icon retaining host slot/rack/global authority. Canvas 1040x580. Original PNG panel images unchanged; the unused footer is hidden. Figma Harmony node 58:2, Shift node 58:178, static deck 58:3. V6 remains in history; its explicit old CMake override is incompatible with V7 and is rejected. Static geometry checks and native power routing test added; Windows render still required. The historical verify_raster_fit.py is for V6 original raster candidate, not V7 collision qualification. V7 design preview is a Figma reference only, never embedded as the runtime UI.

## V11 Elastic Chromatic — visual candidate
Figma active node 70:2; Shift idle 71:2. Static export layers 71:235 (rear optical body) and 71:310 (transparent side plates + large LCD apertures). 1040x550. Rendering order rear -> elastic multi-voice ribbon -> alpha side foreground -> live readouts and controls. 6 original raster sockets/caps and arc family retained; 4 secondary dial bounds 64x64, aligned. Read-only chromatic strip uses the same major/minor intervals as the DSP planner; root and detected pitch-class indicators distinct, Shift explicitly has no scale restriction. Voice readout note labels are nearest-pitch estimates from tracked input F0 and renderer ratios, not independent voice pitch detectors. Ribbon is a telemetry-driven abstract visualization, not sampled PCM or stored history. No parameter/state/audio algorithm/PDC changes. Native visual checks test alpha occlusion, live note strip, hit routing, idle recovery; exact-head CI required. Figma preview uses illustrative audio, not runtime output.
References: https://docs.slatedigital.com/MetaPitch/MetaPitch.html ; https://www.antarestech.com/blog/getting-started-with-auto-tune-and-soundtrap ; https://store.eventideaudio.com/en-it/products/quadravox ; https://cdn.eventideaudio.com/manuals/h90/1.12.5/content/algorithms/harmonizer.html .

## V12 Precision Console — MetaPitch-inspired scoped rail revision
Figma Active 73:2, Shift idle 73:253, static-only backing 73:504. MetaPitch reference https://docs.slatedigital.com/MetaPitch/MetaPitch.html and supplied Large screenshot: full-width cool brushed-metal rails, integrated segmented toolbar, recessed controls, uniform lower-deck knob/value/label columns and center filter lane. Retains V11 middle, original Harmony socket/cap/arc assets, note strip and voice controls. 1040x550. New header controls are native; no fake buttons, no new parameters, no extra footer meter. One shared raster texture (Figma generation) baked in static backing only. Root cause of prior Windows editor creation failure: V11 foreground PNG decoded alpha at (100,200) was 253, not required 255 (center alpha 0). Offline PNG correction snaps near-opaque interior pixels (alpha >=240, four neighbours >=240) to 255, preserves RGB and transparent/edge pixels, verified lossless re-encode roundtrip. Corrected V12 asset retains identical geometry and avoids runtime normalization. Prior V11 native test FAILED at editor!=nullptr; V12 requires new exact-head Windows qualification before closure. No DSP/persistence/latency change.

### V12.1 Unified Titanium
Owner feedback: match top and bottom metal to the original neutral titanium side panels. Figma Active 76:2, Shift Idle 76:253, static backing 76:505. Existing console raster desaturated, exposure/contrast adjusted and neutral gray base applied; seams neutralized. No new generated assets, layout or runtime code changes. Replaces only static backing resource and adds reference previews. Existing opaque foreground, hardware assets, live controls and DSP unchanged. Exact-head native visual qualification required.

## V12.1 control interaction qualification
Preserves artwork, 12 canonical parameter IDs and H2 state. Eight existing digital/frequency readouts gain transparent native exact-entry buttons, percent/semitone/dB/Hz/kHz parsing with strict finite/range checks; HP Off is explicit zero. Ctrl-drag precision and frequency skew are UI-only, no normalized automation change. All edits check contextual mode authority, including programmatic callbacks; disabled dials/readouts cannot mutate state. A/B uses two processor-instance comparison banks (session serialization intentionally unchanged), active bank displayed, survives editor reopen. Factory recall preserves song key/scale as before; voice selection remains cumulative 0–3, not independent muting. Native regression covers all eight readout inputs, seven factory presets, key/scale, Shift disabled writes, cumulative roles, comparison banks and existing power/state/PCM gates. No claim of spectral formant equivalence, 12 dB/oct filters, linked pitch/formant, robot or low-latency mode. Ref: https://docs.slatedigital.com/MetaPitch/MetaPitch.html and https://docs.juce.com/master/classjuce_1_1Slider.html.

Control response qualification adds measured HP/LP attenuation, saturation response, gain, dry/wet mix, stereo width and local dilation PCM tests. Native test adds host preset callback roundtrip/rejected recall, A/B across editor reopen, and exact-entry to processor gain impulse at PDC latency. Two-decimal pitch/gain and tenth-percent readouts now use correct fixed decimal formatting. These synthetic gates do not certify MetaPitch acoustic quality or formant independence.

## M2 Acoustic Quality candidate
Baseline 392f6c0 native and DSP CI passed. Benchmarks: https://docs.slatedigital.com/MetaPitch/MetaPitch.html ; https://cytomic.com/technical-papers/ ; https://www.isca-archive.org/interspeech_2005/cabral05_interspeech.pdf ; https://www.mdpi.com/2076-3417/6/11/368 . Harmony/Shift use smoothed Butterworth TPT HP/LP and bounded LPC spectral-envelope correction, reusing the existing adaptive CausalEnvelope with optional warped source target (normalized knob maps to +/-6 semitone target, not calibrated actual formant shift). No resampled grain dilation in these modes; legacy retains old grain/filter algorithm. Per-role correction uses real delayed mono, actual role sample, valid periodicity/coverage and harmonic support, warmup and smooth release; fixed 5-band EQ and bounded section gains, not full LPC residual resynthesis. Shift Widener adds bounded decorrelated side after wet processing; mono fold preserves mid, no added PDC. Shift width enabled in UI; canonical IDs, state and raster unchanged. Added cutoff/slope and mono-fold PCM tests, updated mode authority tests. Human-vocal listening, objective spectral-envelope oracle and exact-head qualification needed before M2 closure; no claim of MetaPitch acoustic parity.

M2 evidence extension: 32-sample delayed F0 history gates LPC comparisons across note transitions; dormant roles retire envelope state without trigonometry or ongoing analysis. New scoped acoustic workflow checks existing PCM and M1 semantic regressions, independent analytic two/three resonance harmonic oracle (six F0/ratio combinations, neutral aggregate error must improve; non-neutral target error logged, not claimed calibrated), four pinned VocalSet recordings across four variants with partition parity, finite signal, RMS floor and peak bound. Reports measured Linux timing ratios, not physical ASIO qualification, and publishes CSV only. Manual blind listening, robust calibrated formant and full production acceptance remain open. Local component-only C++ check (copied filter/decorrelator equations, not full repository) at 32/44.1/48/96/192 kHz found cutoff amplitude 0.70706–0.70710, HP slope 12.0347–12.0364 dB/oct, mono fold max 1.49e-8.

## M2.1 harmonic-envelope candidate
Exact M2 baseline 7e3177c: 23 workflows successful, 3 skipped. Replace V2-only LPC target fitting with pitch-grid harmonic magnitude measurement, two-period Hann and fixed 512 FFT; remove known analysis LP response, interpolate source log magnitude at target warped Hz, solve regularized joint five-band fixed-pole response fit. Only trusted voiced windows with enough measured harmonics are corrected; no stale fit after F0/warp jumps. Work sliced across analysis ticks; bounded storage and unchanged 40ms PCM latency, no host/state/artwork changes. Existing shared CausalEnvelope retained unchanged as M2 comparator and Harmonice implementation. Independent oracle compares all 18 cases against actual previous DSP and raw wet; strict gates require 6/6 neutral improvements, 12/12 warped improvements and aggregate regression improvement over M2. Model-only ideal harmonic experiment predicted 12/12, not a C++ pass. Exact-head CI and real singer regression required. Still not a calibrated vocal-tract model or blinded listening qualification. References https://doi.org/10.3390/app6110368 ; https://dafx.de/paper-archive/details/EDSTSaO17Gd_0LV03iwDfw ; https://dafx.de/paper-archive/details/-wiHToP9b29bumWU1TyHvg .

M2.1 first candidate native PCM gate failed on the pre-existing two-harmonic formant fixture (47262298550). The intended estimator must reject insufficient spectral support. Keep the old width test intact; exercise formant through an independent multi-harmonic vowel fixture. Add five-rate correction admission, finite output, release, dormant identity and sparse-tone rejection gates. Do not interpret fixture correction alone as calibrated formant validation; the separate 18-case comparative spectral oracle remains strict.

## M2.2 real-time acoustic candidate
Baseline 82e5883 all 23 applicable workflows passed. Shared delayed source spectrum per instance, timestamped immutable publication, role-local destination history and gain state, one destination work slot per decimated tick. 512-point even-bin identity yields 256-point FFT of folded two-period Hann samples, retaining harmonic bins. Lookup compensation prepared off callback, one log magnitude per measured partial, fixed tables shared within instance. No PCM delay/parameter/artwork change. Source and target snapshots use the same absolute analysis tick, role warmup includes snapshot age, source invalidation and role cancellation prevent mixing epochs. 32 butterflies per source tick + 32 per destination tick deterministic ceiling (previous up to 192 across 3 roles). Stats count actual transforms and butterflies, not CPU estimates. Reference: https://ocw.mit.edu/courses/6-341-discrete-time-signal-processing-fall-2005/4ee39a5e74c9f5099ac516ce57215c96_lec19.pdf . Exact-head acoustic, multi-role operation counts and paired benchmark required before closure.

M2.2 qualification adds shared-bank test with three distinct target pitches, all five sample rates, actual FFT counts and max butterflies per tick, independent dormant role and trust-loss release. A/B renderer benchmark uses pinned 82e5883 and exact candidate on the same runner/compiler, synchronized harmonic-rich input, 1/4/8/16 instances at 48/96 kHz, 64/128/256 sample blocks, 1 and 3 voices, three alternating-order runs. Raw mean/p95/p99/p99.9/max callback budget ratios and median summaries retained. Gate median multichannel mean ratio <0.90 and p99 ratio <1.0; deterministic work count gate independent of scheduler noise. No wall-clock WCET or ASIO guarantee.

First paired benchmark (ada7134) failed the mean-ratio <0.90 gate at 0.91423, despite p99 ratio 0.70979 and 5/5 shared-bank tests. No threshold relaxation. Second optimization removes redundant active-role F0 division/trust comparison, caches analysis period and F0 epoch agreement, uses incrementing hop clock, shares TPT normalization between stereo channels (recompute on coefficient change), and skips exact identity drive division at zero drive. Existing filter histories preserved. Retest all acoustic and timing gates against pinned 82e5883.

Second paired timing run 93f9408 retained all acoustic gates but missed mean improvement (ratio 0.91015; p99 0.70527). M2.2 third candidate optimizes the opt-in pitch-resampled grain renderer: cached exact target spacing per period/ratio, reciprocal width frozen at admission, exact boundary tests, active-slot bitmask iterated in identical ascending slot order. Legacy/non-resampled arithmetic remains on the original division/full-scan path. Reciprocal multiplication can change last-bit floating-point rounding in V2 only; require acoustic, pitch semantic, block partition, and shared Harmonice regression. Retain fixed timing acceptance thresholds. No change in scheduling, overlap polynomial, source read or host latency.

Third paired run b29649c failed the mean target (1.14845 ratio, p99 .84216), so the shared grain renderer changes are fully reverted to the exact prior file. No production retention of a measured regression. Fourth candidate uses a real-input packed FFT: 128 complex points recover the required bins of the folded 256 real samples, 448 complex butterflies per transform plus bounded bin reconstruction. Same 512 original Hann samples and original harmonic bins. Compensation lookup no longer computes five unused basis values. Existing tests and timing gates unchanged.

## M3.1/M3.2 live musical candidate — separate and sum
New live instances use immutable zero reported latency and current-sample stereo lead. Harmony Mix is additive backing send, not a dry attenuator. Existing 40 ms causal grain lookback remains wet-only; this is not zero backing latency and does not trigger host PDC. Shift/Legacy in live topology use current dry with delayed wet (neutral Shift uses current dry); fully wet non-neutral Shift retains intrinsic wet delay. H3 state persists live topology, H4 persists historical aligned topology; H1 Legacy and H2 Shift/Legacy restore aligned, H2 Harmony migrates to live. Published instances never change topology/PDC on mode automation. No parameter ID or artwork changes, no shared grain changes. Output gain follows sum, no hidden limiter; allow headroom. Existing correlation sweep supplies bounded octave alternatives, note hysteresis, per-role register continuity, bounded expression transfer and 10 ms ratio slew; causal heuristics, not full pYIN. New five-rate tests check zero lead, stereo side, active backing, partition parity, expression, octave recovery and note stability. Aligned M1 fixtures remain explicit; M2 oracle and paired workload gates unchanged. Physical ASIO and listening remain required. References: https://pubmed.ncbi.nlm.nih.gov/12002874/ and https://ieeexplore.ieee.org/abstract/document/6853678 .

M3 qualification extension: measure actual backing PCM frequency peaks after removing the direct lead, assert settled scale targets, check stable live anchor and stereo-side identity during live key/pitch/mix/role edits. Add direct paired timing against exact M2.2 integration checkpoint c7a3d2a, 6 configurations x steady/dynamic x 3 repeats x 2 versions. Median multichannel mean <=1.10 and p99 <=1.15 in each scenario; prior M2.1 comparison remains mandatory unchanged. Dynamic fixture includes pitch excursions, glides, note jumps, short noise segments and control edits. This tests renderer timing, not whole ASIO pipeline or singer naturalness.

M3 voice-motion correction: slew absolute target Hz, not source-relative ratio, so a changing F0 cannot create ratio-slew target overshoot. Clamp only to existing legal pitch-ratio support. Retain previous octave for <=15-cent boundary excursion while clamping legal ratio; test octave-fold stability during vibrato and monotonic target step. Dynamic benchmark automation uses edit ordinal (not block parity) for actual formant/send changes at every sample rate/quantum. Native zero-PDC mode automation test now seals the lease and consumes each edit in real processBlock. No changes to lead topology or shared FFT/grain.

## M3.3 natural backing renderer
Live additive Harmony only: local source-domain periodicity checks at rate-normalized 1.5 kHz, 24 points/period (two nearby lag probes only on uncertainty), using already captured grain history. Hysteretic admission/trust, 5 ms attack / 2 ms release wet quality, overlap coverage and bounded epoch recovery; cubic interpolation only in live backing. No consonant duplication or lead fallback in wet; original stereo lead remains direct. Use locally corroborated current source F0 for envelope estimation rather than double-delayed pitch history. M2 spectral EQ topology unchanged. Old aligned and Shift modes unchanged. New paired M3.2 evidence on five sample rates: unvoiced leakage, voiced support/reentry, tail, transition difference RMS, actual isolated backing envelope error for three formant targets. No claim that +/-6 semitone output formant shift is calibrated or that synthetic tests establish subjective naturalness. Retain all previous gates and directly compare M3.2/M3.3 performance. References: https://www.fon.hum.uva.nl/praat/manual/overlap-add.html and https://www.mdpi.com/2076-3417/6/11/368 .

## M3.4 adaptive live wet lookback
Live additive Harmony only, 16/24/32/40 ms shared source-age tiers. Choose from source period and minimum legal role ratio with a 1 ms admission reserve when possible. The sufficient nominal search bound is max(1.2 P, P/min(ratio,1)+.56 P+4 samples); actual immutable grain support remains authoritative. Fixed 32-sample decision clock, no shrinking during a sounding phrase, expand only when required for new grain support; no active grain source-position sweep. On retier invalidate local confidence and old source spectrum, retain smooth wet gain and existing grain windows. Dry/host PDC unchanged; aligned/Shift/Legacy remain at 40 ms. The active age is audio-owned offline diagnostic, not a host latency report; the existing backingLookbackSamples() reports the maximum. Detector onset, wet fade and actual acoustic group delay are separate from nominal source age. Previous M3.3 optimized settings are 20-point/1 kHz, cubic only >=1.5, quality-gated recovery, sparse neutral EQ.

M3.4 qualification additionally measures cold acquisition separately from warm response, actual tier expansion/hold/reentry with an externally supplied legal pitch schedule, and isolated wet RMS/support on four pinned real singer clips. Integer admission inequality avoids audio-rate division. No change to pitch detector acquisition algorithm.

## M3.5 fast acquisition and acoustic calibration candidate
Live Harmony only: two independent high-confidence short normalized-correlation frames before first pitch publication, bounded three lag computations per decimated sample, reuse existing storage; full tracker unchanged after lock and fallback on uncertain full history. Formant fit warm-up uses two complete periods plus 6 ms filter settling rather than fixed 40 ms; explicit warp permits bounded +/-6 dB EQ correction, neutral preservation retains +/-3.2 dB. These are EQ bounds, not claims of exact acoustic semitone warp. No lead delay or PDC changes. M3.5 objective qualification must validate isolated PCM, early pitch accuracy/noise rejection, formant response and paired callback timing; human listening and physical ASIO are separate release gates.

M3.5 octave/coherence refinement: harmonic-rich 146.8 Hz at 32k produced competing double-period integer peaks in the full detector, starving formant coherence. Apply two 1.2 kHz detector-only one-pole stages at the decimated rate and fractional peak scoring in expressive acquisition/tracking; keep original waveform, aligned/Shift/Legacy detector path and grain timing intact. No additional FFT or correlation sweep. Qualification retains the original responsiveness threshold rather than accepting weak 32k formant spread.

## Expression candidate: stabilize harmony through vibrato and slides

The released M3.5 note latch could retarget when a normal wide vibrato crossed
its distance threshold for two or three detector frames. At C4 with a
synthetic ±90-cent vibrato, its discrete C4 anchor could flip while the
singer sustained one note. This is not a pitch-detector replacement: the
candidate separates the discrete diatonic note from the wet expressive
residual. Motion classes no longer change the residual gain. Firm,
high-confidence leaps can commit quickly; other passing arches keep the
old note until the destination settles. A missing-confidence frame clears
unconfirmed votes, and true unvoiced input resets the gesture. No future
audio, new buffer, allocation, parameter ID, ABI, or change to the dry path
or wet lookback policy. The existing separate lead/backing paths remain.

Research rationale: DAFx [Realtime system for backing vocal harmonization](https://dafx.de/paper-archive/details/Z9FRw1IGxpECHCigVoJ1jA)
and [Dynamic Pitch Warping for Expressive Vocal Retuning](https://dafx.de/paper-archive/details/sWdlau7ZOhe1JxhbaCEpPg).
This is a bounded causal contour heuristic, not an implementation of DPW
and not a claim of automatic chord recognition or subjective quality.

Test detector-directed ±90-cent vibrato at 4.5/5.6/7 Hz, up/down slides,
clean steps, unreliable frames and voiced reacquisition. A phase-continuous
harmonic vocal fixture drives the full render at 32/44.1/48/96/192 kHz
with exact block-partition parity, measured backing pitches and a current-
sample dry/side check. A stable backing register, no false scale-degree
shift, bounded residual and clean arrival are distinct acceptance criteria.
Blind listening on real sung material and hardware field testing are still
necessary. Sustained chromatic notes are interpreted in the selected key
and scale; the effect cannot infer chord changes from a monophonic lead.

Slow-vibrato refinement: direct-control sweeps cover 3–7 Hz at 24 starting
phases; an actual live render drives a 3.5 Hz harmonic voiced fixture at all
five supported test rates. Small consecutive changes alone can be a slow
crest; the bent-note path now requires five confirming detector intervals
inside a narrow aggregate pitch band, without changing latency or buffer
ownership. This is deliberate decision timing for ambiguous glides, not an
audio delay. Abrupt, corroborated steps retain the fast path. The stress
fixture reproduces note-state changes on the prior candidate, not a physical
ASIO or subjective listening result.

## Role expression candidate

Keep the same discrete diatonic targets; expression runs on the wet path
at the existing fresh F0 clock. Three consecutive consistent alternating
half-cycles corroborate a voiced vibrato. Straight tones, one-way bends and
short notes do not trigger free-running modulation. Once the contour is
corroborated, each fixed role blends a different amount of the source contour
with a small, zero-centred periodic accent (at most 7.5 cents). Backing
contour decays at the end of periodic evidence and resets across note changes
or detector-confidence loss. No audio history allocation, worker handoff,
new lookahead, preset schema or GUI change. Artwork reference:
[Figma Harmony frame](https://www.figma.com/design/TFtmFnyY1ycHSDoBjfDOAc?node-id=25-209).
The separate-and-sum dry lead still owns the current sample, and existing
wet tier, supported ratio and role transition protections remain unchanged.

Saitou et al. separate pitch preparation, overshoot, vibrato and finer
variation in [INTERSPEECH 2007](https://www.isca-archive.org/interspeech_2007/saitou07_interspeech.html).
Ternström and Sundberg measure part-to-part variations in
[Synthesizing Choir Singing](https://kth.diva-portal.org/smash/get/diva2%3A1246598/FULLTEXT01.pdf).
These inform structure, not a claim of trained singer likeness or borrowed
production preset values.

Qualification: require silent modulation on steady tones and one-way slides,
role-specific zero-centred motion on vibrating tones, measurable voice-ratio
contrast in the actual renderer, stable note anchor, finite wet and dry/side
and block-partition invariance across five sample rates. Test human vocals
in A/B before choosing production expression strengths.

Chord arrangement is deliberately separate. The shipping V2 processor has
manual Key/Scale, stereo lead input and no MIDI port. The existing MUSIC
chord watcher is owned by the separate legacy ChannelHarmonyProcessor. Do
not silently redirect its guide or infer chords from one note. A subsequent
candidate should transport timestamped, confidence-gated chord evidence on
an existing authorized route, revert to manual Key/Scale on invalid/lost
evidence, and test distinct voicings over the same lead and different chord
progressions. No corresponding public control has been added here.

### Phrasing check on independent annotated vocals

The narrow-band slow-vibrato gate above was too conservative on real
short and moving notes. The current policy uses corroborated larger
leaps, a near-note acceleration followed by a confirmed step, and longer
same-destination evidence only for ambiguous adjacent contours. Clean
steps still commit quickly; the 3–7 Hz, 24-phase stress gate and actual
3.5 Hz five-rate renderer remain mandatory. Decision latency on ambiguous
wet note transitions is distinct from lead PCM latency (still zero added).

An offline engineering comparison used all 40 clips of
[Vocadito v3](https://zenodo.org/records/5578807) (Bittner et al.;
CC BY 4.0, archive MD5 dea40fd18f14d899643c4ba221b33a46).
Same compiler, starting gain, manual Key/Scale and V2 route in both arms.
Measure only fairly settled frames where both note annotations agree and
voiced F0 is near that note; apply the same 45 ms observation offset in
both arms. With 68,694 tracked eligible frames, Beta.1 had 59,877 anchor
matches (87.16%), the former expression draft 35,404 (51.54%), and the
revised contour policy 59,596 (86.76%). This is an engineering check on an
independent recorded corpus; these annotations do not define the correct
backing arrangement or an audible-quality ranking. It does not substitute
for the owner's level-matched musical audition. No dataset audio is
vendored or distributed with the plugin.

To repeat the corpus comparison locally, build `verify_phrase_ab.cpp`
with C++20 against each checkout's `engine/builtin_fx/harmony_v2` include
directory (Beta.1 and this candidate). With Python 3.11+ and NumPy, pass the
licensed archive downloaded separately and both executables:

```sh
python scripts/harmony_v2_phrase_ab.py --archive vocadito.zip \
  --beta ./harmony-beta --candidate ./harmony-candidate --out ./phrase-evidence
```

The audit writes numerical reports, not audio, by default. With both executables built from the current `verify_phrase_ab.cpp` harness, add `--audition-clips 4,12,22,34` to export blind RMS-matched A/B WAVs at one and three voices, with lead and backing-only. Keep `audition/REVEAL.json` closed until after listening; the archive remains a separately downloaded CC BY 4.0 input. Per-clip
outliers still warrant listening, even when aggregate note agreement is
within the paired baseline tolerance.

## Native Live Piano
[Editable Figma states](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1174-62).
The recessed piano replaces the waveform within the existing editor; the manual key/scale and voice controls remain authoritative. The lead uses detected F0, and each backing note uses the engine's rendered ratio plus stem activity. These are estimates from engine telemetry, not isolated measurement of pitch after the FX mix. Zero Mix suppresses backing lamps, and silence, bypass and stale telemetry clear the lamps. Unison keeps separate voice markers on one key. The octave window is stable until a note would be offscreen.
The GUI-only model rebuilds the existing opaque software tile only on note/window/mode changes. No DSP, parameter, preset, routing or latency change; no automatic chord indication until Follow Music has verified data.

### Compact Titanium editor
[840 × 412 Figma source](https://www.figma.com/design/TFtmFnyY1ycHSDoBjfDOAc?node-id=92-2).
Reflow (not window scaling): retain the original machined knob pieces, widen the piano
from 520 to 560 logical pixels, consolidate voice readouts/toggles in one row, and
keep the six parameter readouts and their text-entry targets aligned. The filter
rail and exact-entry buttons retain their native bindings. The redundant chromatic
strip and duplicate piano legend were replaced by the voice row and header key/scale.
Held notes do not repaint the piano; brief silence clears lamps without moving the
keyboard, whereas stale telemetry returns it to its home octave. This distinction
is asserted by the real JUCE PCM/raster test. No change to DSP, latency or preset state.

### Live UX / DSP audit (2026-12-15)
- **What the piano means:** lead is tracked F0; backing lamps are qualified by synthesized-stem activity. In Shift, audible dry continuity is not a shifted voice: the Shift meter now observes only the synthesized contribution before the fallback is added. Voice buttons set a backing *count*, not three independently latched mutes. The UI labels/tooltips describe that contract. No DSP routing is controlled by the piano and no work is added to audio for its paint cadence.
- **Optimization experiment, not shipped:** hoisting nominal support and pitch conversion to each fixed render span was tested against the current base. PCM was byte-identical across 17,806,336 bytes; paired steady measurements sometimes improved but dynamic tail timing was inconsistent on this shared host, so the candidate was not promoted. This commit changes Shift stem telemetry only in the renderer; it does not alter grain admission, sound, presets, or reported latency.
- **Qualification:** the historical M3.3 comparison on source c1688b3 reports 1.1275× steady mean and 1.0972× steady P95; dynamic mean/P95 is 1.0213×/0.8782×. This compares to M3.3, not to the prior GUI commit and not to full mixer CPU. Do not waive it, infer hardware headroom, or interpret 0 added dry/PDC as 0 wet/device delay. Evaluate 48 kHz at 64/128 frames on Windows ASIO, one and multiple live inserts; capture p95/p99/p99.9, max callback, deadline misses and driver XRuns when available, with editor active and idle. Use matched settings and report dry latency, wet onset and control/chord recognition separately.
- **Musical direction:** use a loudness-matched real-singer A/B on solo backing and with lead, including quiet phrases, sibilants, jumps, glide, held vibrato and breaths. Judge timbre, phrase articulation, note choice and independent voice movement separately. Keep manual Key/Scale and current presets until evidence justifies a change. Using a separate accompaniment input is the precedent in [TC-Helicon VoiceLive Touch](https://mediadl.musictribe.com/download/documents/tchelicon/voicelivetouchcompletemanualengv1-2.pdf) and the [DAFx backing harmonizer](https://dafx.de/paper-archive/details/Z9FRw1IGxpECHCigVoJ1jA). [Saitou et al.](https://www.isca-archive.org/interspeech_2007/saitou07_interspeech.html) gives a rationale for separating contour, duration and spectral envelope, not for random per-note detune.
- **Future Follow Music:** explicitly opt into a clean selected accompaniment channel, not lead/MAIN/FX return. Use one bounded non-audio-thread analyzer per shared source; publish timestamped evidence, invalidate on seek/reroute/timeout, and use a mode-specific manual fallback rather than showing guessed chords as real. Separate bass evidence from harmonic evidence; modest progression context, not a hard key lock. Validate chord accuracy including inversions and borrowed chords, abstention and recognition delay on real annotated music. [Mauch and Dixon](https://www.eecs.qmul.ac.uk/~simond/pub/2010/Mauch-Dixon-TASLP-2010.pdf) motivate joint context, not a requirement to run their offline sequence method in the audio callback.
