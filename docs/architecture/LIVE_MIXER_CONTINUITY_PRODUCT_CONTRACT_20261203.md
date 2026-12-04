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

## Coherent shared-output batches
Extend the existing external target slots with a single CONTROL publication stamp and two preallocated AUDIO snapshots. Validate every target before writing. If a callback overlaps publication it renders the previous coherent target plan instead of spinning or accepting partial changes; unchanged blocks perform one stamp load. Preserve the previous audio plan during continuous graph adoption. All EXTERNAL references of a shared logical port can now move together without rebuilding graph, muting MAIN/STREAM, or replacing FX/PDC history. UNBIND is deauthorization and performs no vendor inventory call. MAIN/MONITOR hardware ownership remains a separate verified operation. Tests exercise invalid batch all-or-none rejection, stale epoch/revision, concurrent writer/reader PCM coherence, shared alias rebind/unbind and GUI admission. Native execution and integrated qualification remain pending.

## Same-format shared input remap

For already scheduled physical sources with unchanged topology and compatible sink timing, publish all changed capture targets together. The existing 64-sample source crossfade runs inside the installed graph. MAIN and an independently selected STREAM source keep rendering. The logical assignment is accepted on CONTROL and the input panel shows the transition until the callback receipt arrives. A change in source format, scheduled sources, virtual input namespace, or a shared remap requiring new PDC feeder grouping still uses the prepared graph and its late publication gate. Driver identity and pin verification still precede publication.

The existing WIRE and channel deletion handlers already use deferred retirement receipts. The publisher also has synchronous retirement paths for other callers, so complete control-thread wait removal still requires call-site coverage. Returned vendor FX faults have slot-local aligned dry where eligible. Hard hangs in the default in-process VST3 path can still stop the primary callback. The Windows process-isolated host currently requires qualification opt-in. Abrupt vendor calls on the device-control path can still stall it while they are in flight.


## Independent latency for live channels

The installed native ChannelId graph no longer adds PDC across channels by default. Physical and player inputs, WIRE and BUS fan-in, MAIN, MONITOR, and live external taps keep the actual latency of their signal paths. An FX placed after a sum is shared processing, so its own latency applies to every source passing through that sum. The per-channel STREAM tap consumes the already-rendered PCM. Independent clock bridges and hardware callbacks keep their existing transport constraints.

Explicit MAIN/MONITOR alignment still uses the aligned graph and is scoped to the current verified device session. This is useful for parallel copies of correlated audio whose timing must match. The independent mode can expose phase differences between compensated and uncompensated versions of the same signal. Direct taps remain independent even when aligned MAIN/MONITOR is selected, including channels sharing one physical output pair.

The control thread still computes earliest/latest path evidence and accounts for legitimate insert bypass history. Independent paths allocate no PDC sample rings. Steady zero-delay external output mixing uses a direct accumulation loop. Repatches retain the existing bounded fade and callback receipt. Device buffering, FX latency and physical round-trip validation are separate.
