# Multiband Dynamics V4.1 — Professional Operator Edition

Status: editable Figma design handoff, not implemented DSP or native GUI. This is scoped to the new Multiband Dynamics FX. Do not alter any already-accepted mixer or FX. The current main tree at 5c7547cf71b0555d5c1bfbb0234a1566ad9465f0 contains no dedicated Multiband Dynamics implementation identified by the tree inventory; SonKu multiband research is unrelated. Recheck live source before implementing. The hardware authority is [ARSONMIX_HARDWARE_VISUAL_CONTRACT.md](ARSONMIX_HARDWARE_VISUAL_CONTRACT.md), not a new skin or alternate public preview.

## Exact design handoff

All frames are 1040 x 560 logical px; prior V4 frames remain in the same Figma file. Reuse the actual mixer PNG fader, V51 LED geometry/optical stops, spun-metal PNG thumb, recessed rail and brushed chassis. Do not stretch LED pitches or flatten the whole editor to an image.

| State | Figma node |
|---|---|
| Selected band / Pre | [41:1213](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-1213) |
| All bands quick edit | [41:1505](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-1505) |
| Limiter | [41:1779](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-1779) |
| Expert | [41:2068](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-2068) |
| GR history | [41:2353](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-2353) |
| Spectral GR estimate | [41:2629](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-2629) |
| FX bypassed, editable | [41:2902](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-2902) |
| Pre + Post overlay | [41:3195](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=41-3195) |
| Solo active | [44:1860](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=44-1860) |
| Linked edit | [44:2160](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=44-2160) |
| Crossover learn review | [44:2460](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=44-2460) |
| Numeric edit | [44:2760](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=44-2760) |
| Post | [44:3060](https://www.figma.com/design/XpndIYUiNu8O58r7e5i4PQ?node-id=44-3060) |

Design evidence: 13 editable state frames, 515 visible button-face rectangles inspected for same-parent overlap, zero overlaps found by that scoped check, two mixer fader component instances per frame, 8 or 12 V51 meter lane instances depending on state. Render inspection covers the new states and primary refinements. These are static fixtures, not interactive or audio tests; geometry check does not prove all text/hitbox/DPI interactions. Figma local component copies do not imply automatic library sync.

## Operator state and actions

Separate UI-only view state (selected band ID, display mode, open editor, focus/edit draft, analyzer freeze) from native accepted processing state (stable band IDs, crossover topology, parameters, enable/bypass, solo mask, links, channel mode, input/output trim, gain-match settings). Follow existing native ACK/readback/revision/epoch contract; do not add another transport or accepted state owner. A view change must not send a DSP mutation or alter audio. Keep analyzer view, selected band, and open editor independent. Selecting a band directly in graph or navigator must not toggle solo or bypass.

| Control | Required behavior |
|---|---|
| All Bands | Direct drag/numeric entry for threshold, ratio, makeup; Details opens that band; no implicit link or solo. |
| Numeric editing | Double click value to edit, Enter validates/commits, Esc cancels; Shift fine drag; reset via explicit reset gesture or context action, not ambiguous double-click. Clamp to engine descriptor; rejected request restores actual readback. Keyboard and accessibility focus visible. |
| Threshold | Detector-relative dBFS, drag maps to same scale as input detector; no accidental click-to-seek on unrelated meter. |
| Ratio / GR Range | Ratio >= 1 for compression; Range is negative dB bound on compressor attenuation, 0 means no compressor attenuation. Do not conflate with limiter GR. |
| Attack / Release | Log time mapping within engine-supported range, ms units; adapt release semantics explicitly, manual value remains visible if it is the algorithm reference. |
| Makeup / Band Mix | Per-band, not master; explicit automatic makeup contribution vs manual offset; 0 dB reset; show actual combined gain if supported. Global FX Mix is separate. |
| Compressor / Limiter | Editor disclosure independent from processing enable. Opening or closing a bank must not enable a stage. Stage-specific response/threshold and GR; combined curve only when clearly identified. |
| Expert | Per-band knee, detector, stereo link, sidechain and adaptive release; global crossover slope, phase, lookahead, Stereo/M/S. M/S target Mid/Side/Both only if engine supports independent edits. Unsupported modes unavailable with reason, not fake controls. |
| Link bands | Explicit mask and scope shown; change numeric parameters by relative delta from accepted baseline in parameter's natural domain (dB, normalized/log time, etc.) with clamp per band. Do not copy absolute values, silently link stage toggles, or imply global mode changes. One grouped undo transaction. |
| Solo | Explicit band audition, global indicator and clear action; selection independent. Use approved monitor routing if available. If solo changes program output, label that fact and require explicit audition action, not automatic output routing; no silent persistent solo on preset recall. |
| Band bypass | Bypasses processing for band while retaining reconstruction and intended summation; not mute. |
| FX bypass | Header and I/O reflect one accepted bypass bit; user may edit parameters while dry, no automatic re-enable. Maintain time alignment and documented I/O trim behavior; bypass transition click-free. |
| Crossover Learn | Learn analyzes without committing; preview proposed ordered frequencies; Apply commits atomically only after validation; Cancel/timeout leaves accepted crossover unchanged. Validate sample-rate bounds, minimum spacing, and band identities. |
| Gain Match | Stable, bounded comparison compensation; no chasing transients, gain jumps, clipping concealment or unannounced interaction with auto makeup. Clearly show active state. |
| Clip / peak / max GR | Independent latched peak and clip indications, reset via deliberate click; do not imply true-peak unless measured. |
| A/B, undo/redo, preset | Use existing canonical history semantics; atomic parameter set, stable IDs; view changes not included in audio history. |

## Telemetry / visualization contract

A single bounded native snapshot, tagged by graph generation, parameter revision and sample position, provides input/output levels, detector levels, compressor and limiter GR, clip and max-hold, FFT pre/post and actual latency. Publish without blocking/allocating in the audio callback; FFT and history work on appropriate bounded non-RT analysis paths. GUI consumes latest coherent snapshot at bounded refresh, never invents fresh DSP measurements; stale/invalid values explicitly absent. FFT and filter response use distinct semantics/scales. Pre/Post overlay must be time-aligned, same FFT window, normalization, tap definitions and frequency grid. Freeze affects display only. Axis labels reflect real calibration or relative FFT shape. Display a readable actual sample rate and latency (samples/ms), not guessed zero.

GR is non-positive dB attenuation; meters show positive magnitude downward on independent 0..12 dB example scale. Input dBFS uses its own 0..-60 dB example scale. V51 cells retain 14 px pitch and 12 px optical cell; derive active counts from actual meter mapping with saturation. Numeric GR retains actual value beyond displayed scale with overflow indication. For selected band fixture, compressor GR -6.2 dB, current range -12 dB, max -8.0 dB and 5 illuminated GR steps on the 137px example; the history endpoints are [-1.2,-2.8,-6.2,-0.7] dB. Meter fixtures are illustrative, not recorded audio. At runtime match all current GR consumers to same measurement window/definition, and differentiate peak/average if used. Limiter example -0.8 dB is independent of compressor GR. No per-band limiter guarantees master true-peak.

Spectral GR estimate is not an FFT measurement: use actual crossover transfer functions and accepted band gains, including phase/reconstruction if available; distinguish an approximate weighted magnitude estimate from measured spectrum. The design illustration uses normalized positive crossover weights, not a claim about deployed DSP. For bypass, GR reads zero (or unavailable if telemetry inactive), Pre/Post reflect actual tap definitions, and stored editable curve is visibly a setting, not applied response. Static transfer graph must derive from real engine laws (knee, ratio, threshold, range, stage makeup, mix as applicable); do not use mock hard-knee curve for soft-knee enabled state. Plot stage-specific reference with calibrated axes.

## Acceptance / next source milestone

- Exact approved GUI asset parity, compact 1040x560 at logical 1x, no collisions or clipped hitboxes at supported scale/DPI; verify rendered native and keyboard/pointer paths.
- Targeted deterministic tests: view selection/disclosure is audio-neutral; linked edits preserve relative offsets; solo clear and bypass canonical state; learn cancel and atomic apply; numeric entry invalid/escape/rejection; parameter mapping bounds and reset; gain match and stage enable transitions.
- Telemetry tests: same revision/sample position across consumers, GR history endpoint consistency within defined refresh/ballistics, independent scales and peak reset, bypass and stale data, FFT tap/normalization, actual transfer vs DSP for representative settings. Keep RT bounded and no new callback/render owner.
- Audio tests once engine exists: crossover reconstruction and phase, neutral/null response, transient behavior, limiter and compressor independence, bypass continuity, latency/CPU, no clicks or instability at parameter change. Physical listening and live/Windows field qualification remain separate.
- Follow existing FAST exact-head policy. This design-only change does not authorize Windows build, installer or release. No runtime test or FAT claimed. Next milestone is native isolated Multiband Dynamics EngineCore and telemetry/control contract, then exact Figma V4.1 native editor and real interactions; retain all accepted FX and single approved mixer GUI.

