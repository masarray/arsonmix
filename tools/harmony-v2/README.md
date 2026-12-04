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
