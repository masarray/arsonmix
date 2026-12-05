# RappSon engineering contract — isolated modular monolith

## Product workflow
Antares EFX+ reference: real-time tune + modular vocal FX + Motion generator.
Source: https://www.antarestech.com/documentation/auto-tune-efx-plus/motion-pattern-generator
Source: https://help.antarestech.com/hc/en-us/articles/41106251176724-Auto-Tune-EFX-Auto-EFX-Multi-Effects-Tips-and-Tricks

RappSon keeps its own optical design. Separate module select from enable; contextual
XY must expose the selected algorithm's real units and independent saved values.
Motion has explicit trigger, tempo/rate, gate and mix. Do not silently overwrite
user parameters when switching tabs. Preset audition must support cancel/commit.
Current M2 slice implements parameter synchronization, not these remaining FX features.

## Boundaries
One isolated build root tools/rappson, one eventual plugin binary, separate C++ layers:
- Domain: range/validation/scale/explicit stable parameter IDs; no JUCE GUI.
- Model: processor-owned canonical parameters (APVTS integration pending).
- ViewModel: message-thread projection, gesture state, dirty bitset, no DSP authority.
- View: JUCE components; notifications disabled for model-to-view updates.
- Host adapter: VST3 lifecycle/automation/state serialization/latency (not yet integrated).
- DSP: prepared fixed-capacity Tune, EFX and Motion stages (not yet implemented).
No dependency from audio callback to editor or GUI lifetime. No mixer changes.

## Synchronization
UI intent writes immediately via ParameterPort; host gestures begin/end exactly once
per active parameter, duplicate values suppressed only if canonical read agrees.
During drag, host changes cannot overwrite the active visual projection. On release,
read the latest authoritative core value, including clamping/rejection. No final
stale write on mouse-up. Changed parameters are coalesced into a fixed dirty bitset
at 30 Hz; no UI callback on unchanged idle polls, no notification echo. Gesture and
event semantics must never be coalesced away. This model assumes synchronous
acknowledgment for local writes outside a gesture; future asynchronous adapters
need explicit revisions/ack rather than timeout-based retries.

## Real-time/lifecycle
No locks, allocation, I/O, GUI, message posting or unbounded retry on processBlock.
Use atomic scalar reads or a bounded prepared snapshot for compound graph state;
do not pretend independent atomics are a transactional snapshot. Telemetry is lossy,
bounded, separate from parameters and never drives control values.
Use RAII ownership; close active gestures, stop timers and clear callbacks before
destroying controls. Engine outlives port; port outlives editor. No detached threads.
APVTS copyState/replaceState must not execute on audio thread (JUCE docs):
https://docs.juce.com/master/classjuce_1_1AudioProcessorValueTreeState.html

## Acceptance gates
M2a: pure C++ model and sanitizer tests, isolated native compile and component
smoke including an APVTS test-only processor, host automation and state restore. M2b: actual Figma parity at 100/125/150/200%, editable readout, independent
FX slot state and XY, preset save/restore/A-B, keyboard navigation, focus/drag,
no-op idle repaint, UI resource measurements, repeated open/close under native
sanitizers. M3: implement DSP independently with recorded vocal corpus, latency
alignment, parameter smoothing and host automation stress. M4: VST3 validation
and ArSonMix/reference host qualification before admission.
Do not claim release-ready from a model-only pass.

## M3 implementation contract
See [M3_DSP.md](M3_DSP.md). Source implementation now exists under dsp/; acceptance evidence is reported by CI, not inferred from source.
