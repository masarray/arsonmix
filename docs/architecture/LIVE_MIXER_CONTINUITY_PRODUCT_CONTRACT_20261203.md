# Live mixer continuity behavior — product contract (2026-12-03)

Primary documented product benchmarks (not reverse-engineered internals):
- Waves eMotion LV1: https://www.waves.com/support/waves-live-common-questions-answered ; automatic server failover and PDC, dedicated SoundGrid architecture (not equivalent to native ASIO). https://www.waves.com/emotion-lv1-tutorial-1-5-setup-mixer-settings documents configurable patch warnings. https://www.waves.com/emotion-lv1-tutorial-5-2-match-sessions-inventory documents retaining unavailable inventory/patches.
- Bitwig: https://www.bitwig.com/userguide/latest/vst_plug-in_handling_and_options/ ; selectable process isolation and resource trade-off.
- Cubase: https://www.steinberg.help/r/cubase-pro/16.0/en/cubase_nuendo/topics/optimizing/optimizing_asio_guard_c.html ; preprocess eligible work, not live inputs.
- Ableton: https://help.ableton.com/hc/en-us/articles/209072409-Delay-Compensation-FAQ ; maintain time alignment. https://help.ableton.com/hc/en-us/articles/209070329-How-to-avoid-crackles-and-audio-dropouts ; diagnose CPU/buffer/driver and plugin problems rather than assuming one cause.

## Product rules
Running intent is separate from physical availability, operator STOP/PANIC, transaction lifecycle and FX health. Keep the last good graph running during preparation. Metadata never enters a physical gate. A failed candidate leaves the old sound intact. A lost source or destination affects only that route if hardware permits; no substitute device or amplifier without verified consent. Isolate a failed serial insert with qualified aligned dry; wet-only/instrument paths may need local silence. Recover the same device automatically with the original running intent; explicit STOP/PANIC supersedes pending recovery. Explain exceptional actionable states once; no routine operator mute/rearm. UI ACK means accepted control intent, callback readback means applied PCM; do not conflate them. Avoid calling the vendor merely to revoke authorization. Never wait on audio thread. Pre-existing asynchronous channel/WIRE retirement is already used in production handlers; audit remaining synchronous paths before declaring M3 done.

## This change
Logical input definitions bypass driver reads and topology continuity coordinator. Single local external UNBIND and existing direct NONE use accepted identity without driver inventory. New physical output targets still require fresh proof and reject known stalled driver. Preserve stale-epoch/revision and shared-port restrictions. Chromium regression now exercises live ADD/BIND/ASSIGN/CLEAR, including rejection ACK and shared-port gate, without faking a PCM graph revision. Existing exact-HEAD FAT for 1bde2802 is independent; new native and Chromium qualification required.

## Next blockers
Live physical source reassignment and multi-target patch need atomic batch/continuity proof; in-process vendor hard hang remains uncontained; full session state export for legacy in-process FX may require quiescence; physical ASIO/Waves and low-spec glitch/latency tests still needed. No claims of zero interruption under arbitrary hardware failure.
