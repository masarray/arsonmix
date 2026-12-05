# RappSon M5d — attended field acceptance (not executed by CI)

## Candidate admission
Use only the exact-head Windows qualified artifact (host including 56 actual VST3 profile impulse cases and late recall, pluginval, SDK and session smoke). Verify `buildinfo.json` and SHA256 of `RappSon.vst3/Contents/x86_64-win/RappSon.vst3` with Get-FileHash. Back up the previous module and Show; use a separate test Show, not a live production system. No automatic FactoryFX bundling or release. Record source and binary SHA256, actual ArSonMix host build, OS, interface/driver, device settings and operator/date.

## Configuration contract
Default 32ms Legacy; old RAPPSON_STATE_1 session and sound presets remain valid. Non-default host session stores RAPPSON_SESSION_2 plus profile and original strict parameter snapshot. No new automation IDs. Sound presets and A/B do not change session profile. Eight combinations, 12/20/32/48ms × Legacy/Advanced. Fast12 is restricted to estimated F0 >=160Hz; unsupported or uncertain input can remain dry. The footer shows selected/requested and active profile. An asterisk means pending. Stop audio and reinitialize host audio engine (or save/reload and reinitialize if required); confirm active display and actual PDC before monitoring. Transport stop alone may not reprepare. Hosts that restore state after prepare must reprepare explicitly. Do not interpret pending as active. No dynamic PDC switch.

## Physical FAT procedure
1. Verify isolated install and host scan, CID unchanged, editor open/close/reopen at 100/125/150% DPI. Check two independent instances, controls, live telemetry, preset recall and session recall. Confirm old session opens as 32ms Legacy and sound presets do not change profile.
2. At 44.1/48/96kHz and supported 64/128/256 sample buffers, run all four advanced profiles plus legacy reference. For each, reinitialize; confirm active profile and host latency samples (round(rate × ms/1000)). Record callback overload/xruns, CPU and process working set. Stress two instances with tune, motion, duet and creative FX; 15 min at intended stage setup, zero unexplained dropouts/crashes; 20 editor reopen cycles, no sustained memory/handle growth. Record observed data, not assumptions.
3. Use physical line-output to line-input loopback at safe levels (no phantom power or speaker-level connection; mute monitor/feedback routes). Record baseline round-trip and plugin-path round-trip using identical interface buffer/routing. Use impulse or coded burst cross-correlation in recorded WAV; repeat at least 10 times. Bypass path should add declared plugin latency within one sample after alignment in a controlled uncompensated route; if host compensates recording timestamps, document that and measure raw monitor route. Report median/range, not just declared PDC. Check parallel dry/wet alignment and two serial instances in CH/AUX/MAIN paths.
4. Level-matched blind A/B on actual rap/trap phrases (low male/high voice, fast syllables, sibilants, plosives, transitions, sustained vibrato). Match perceived/loudness level without clipping; listen to hard tune, natural Humanize, Throat and Motion; retain unprocessed reference and aligned WAVs with consent. Record artifacts, pitch jumps, intelligibility, timbre, monitoring comfort and preference. Fast12 low voice fallback is a known restriction, not universal eligibility.
5. Restore baseline Show/module if failed. Do not approve public release if any mandatory gate fails or evidence is missing.

## Receipt (complete per actual run)
- Source SHA / binary SHA256 / host SHA:
- Operator / date / Windows version / audio interface / driver version:
- Profile requested / active / sample rate / buffer / declared samples / observed loopback samples (10 trials):
- Baseline and processed WAVs / capture method / routing/PDC screenshots:
- Xruns / CPU p95 and peak / working set before-after / editor reopen:
- State recall / two-instance / graph / DPI:
- Level-matched listening clips, observations and preference:
- Defects / rollback / explicit PASS or FAIL per gate:
- Overall physical admission: NOT RUN until evidence exists.

CI simulation and synthetic/corpus tests are not physical or perceptual acceptance. Keep #1063 and #1069 open until attended evidence is reviewed.
