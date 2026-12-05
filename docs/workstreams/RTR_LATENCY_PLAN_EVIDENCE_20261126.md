# RTR-4A — accepted graph latency evidence (read only)

## LIVE-FIRST terminal sinks — 2 December 2026

Independent MONITOR uses the same selective fan-in planner as MAIN when the native publisher is LIVE-FIRST. Both terminal sinks retain earliest/latest sample positions and separate capture retarget fences. Equal arrivals skip ancestry grouping. Explicitly aligned MONITOR and BUS contracts are unchanged. Scoped PCM and exact-head GUI/native checks are required before qualification.

## LIVE-FIRST MAIN — 2 December 2026

The native mixer aligns MAIN feeders that share upstream PCM, including different strips patched to the same capture pin or player deck. Feeder sets with distinct sources sum at their own arrival times. A BUS still aligns its incoming audio before processing or forwarding it. Route separate captures that intentionally require phase alignment, such as multiple microphones on the same instrument, through a common BUS. An explicitly aligned hardware MONITOR retains its shared timing with MAIN.

All delay targets and capture relationships are prepared on CONTROL. A source change that would put one capture on different MAIN timings, or separate previously shared captures, uses the existing prepared source transaction. An unsettled source fade keeps its prior pins protected until callback readback. Previously installed FX remain active according to their rack state and retain declared latency, including aligned bypass.

The MAIN indicator shows a range when admitted paths have different delays. The earliest and latest include common MAIN FX. Driver input and output hints remain separate from the callback period and are not wired-loopback results.

## P0 latency correction — 2 December 2026

The MAIN/MONITOR group and direct taps now have distinct output alignment targets. MAIN and MONITOR reserve their device pins. Direct taps can mix on a shared pair and repatch live, so their prepared histories retain a common reference. The existing MONITOR timing policy still applies within MAIN/MONITOR. Keep these independently timed outputs separate when electrical or acoustic summing requires sample coincidence.

The Audio I/O estimate uses driver input and output hints plus the accepted MAIN graph delay, in samples at the active rate. In the diagnostic report, `nativeLatencyPlanAlignedSamples` is the MAIN target and `nativeLatencyPlanPotentialDirectMax` is the prepared common direct-tap target. A potential tap can have no patch or callback receipt. Neither value measures the hardware round trip.

An identical 48 kHz, 128-sample PCM fixture measured 5,760 → 0 samples at MAIN, both with the unrelated direct tap armed and with it unarmed. Two sources summed on the armed direct pair still aligned at 5,760 samples. This fixture demonstrates the graph defect independently of the reported 123.6 ms field incident, which needs the affected configuration and wired-loopback verification.

## Original read-only increment

A source-only or otherwise potential direct-output lane can contribute to the current global alignment even without an armed direct output. The prepared DAG already computes each sink's pre-alignment arrival and potential direct-tap maximum. Export these exact values from the same accepted epoch/revision, with the first maximum direct candidate's stable ChannelId and tie count. If the potential tap maximum strictly exceeds both sink arrivals it raises the common alignment target. No claim that a tap is armed, that its rack is the sole cause, or that this is measured physical RTL. A bypass request remains aligned.

No audio callback code, delay allocation policy, route, auto-bypass, buffer, or approved GUI changes. This is the read-only first slice of RTR-4, not automatic low-latency mode. Next: explicitly authorized topology planning and safe transitions; actual vendor/ASIO qualification still required.

Regression extends the existing exact PDC impulse + heap guard test to PRE/POST, source-only 19-sample lane vs 10-sample MAIN and zero-sample MONITOR, stale epoch/revision and rejected candidate preservation. Test execution pending exact CI. No canonical RC or release mutation.

The existing cheap Logical Mixer C++20 workflow now explicitly compiles and executes this PDC test (including test-only changes in its path filter), so a skipped Windows job cannot be confused with its result. Export the read-only planner keys through the existing compact health snapshot as well; #930's Main.cpp editor/session hunks do not overlap this key list. No new build workflow or FAT dispatch.
