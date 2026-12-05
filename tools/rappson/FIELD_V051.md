# RappSon v0.5.1 — FIELD feedback recovery

Based on the operator's v0.5.0 screenshot and live speech/singing report. Prior automated qualification did not prove subjective quality or actual hardware reliability. No claim of Auto-Tune parity.

## Verified source findings
- Chassis displayed numeric telemetry and status only; no pitch-history renderer. Scale buttons rendered enable state only; no live pitch highlight. Drag handle rendered an insertion line but no moving module. Rounded outer chassis conflicted with host-owned native titlebar.
- Legacy initial parameter set enabled Duet, Tube, Compress, Echo and Mutate. Mutate is bipolar ring modulation (4 Hz default, depth 40%, mix 20% = intentional 8% modulation). Echo, duet and compression may also affect perceived clarity. This is a plausible source of periodic pulsing, not proof of hardware crackle root cause.
- New host and standalone preview instances start with creative rack OFF, individual creative effects OFF, pitch correction and formant enabled. Existing saved sessions and explicitly selected factory presets retain their settings. Old DSP fixtures remain explicit to preserve baseline PCM and comparison evidence. FX master OFF allows isolation without losing rack settings.

## Native visual/interaction changes
- Original 860x510 layout and parameters retained. Square shell, layered graphite gradients and defined edge highlights. Real time-bounded 72-frame pitch history, separate target and actual input estimate, actual peak history even during unvoiced sections; no simulated live data. Amber outline = detected input pitch class, cyan fill = target note, bottom stripe = enabled scale note. These are correction-mask controls, not a sound-producing instrument. Live states are message-thread-only and do not write parameters.
- Creative cards show a captured module image attached to pointer delta, insertion target, commit on valid drop; cancel/focus/visibility/topology change clear preview. Fixed pitch modules remain fixed. No audio-thread GUI calls, new dynamic audio buffers or allocations.
- Figma reference: https://www.figma.com/design/7s1p88PYLWreS4sOhpzYOK?node-id=51-495 (illustrative voiced state; not measured audio).

## Remaining field verification
1. Load a NEW instance in a separate Show; or disable FX ON and PLAY in existing state. Keep buffer, device, rate and gain constant. Compare bypass, TUNE off, TUNE on in 32ms Legacy then 32ms Advanced; reinitialize host for profile changes. Test clean speaking and sustained vowels with deliberate pitch glide, then independently enable Duet, Echo, Mutate. Record real output and exact host/driver/buffer plus whether crackle coincides with device xrun, clipping, note transitions, or creative effect.
2. Repeat with GUI closed/open and compare VSTHost vs ArSonMix. Screenshot pitch history/keyboard; drag Tube across rack; verify no motion on cancelled drop and no stale key on silence.
3. The present commit preserves pitch resynthesis algorithms. If crackle persists in clean mode, next DSP task is captured residual/epoch-coverage diagnostics and blind level-matched comparison; do not hide error via limiter or change latency/thresholds without evidence. 12ms is high-voice-only; use 32ms or 48ms for low notes.

References: https://www.antarestech.com/documentation/auto-tune-efx-plus/pitch-correction-controls ; https://help.antarestech.com/hc/en-us/articles/41116824103700-Auto-Tune-EFX-10-Release-Notes ; https://docs.juce.com/master/classjuce_1_1DragAndDropContainer.html ; https://signalsmith-audio.co.uk/code/stretch/ .
