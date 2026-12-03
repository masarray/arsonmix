# Continuous audio pipeline — output definition isolation

Baseline: PR #1034, 8a7a7110d4991d0484c986394a71434b44e253e8. Stage separately while exact-source Windows FAT 47090157054 is running.

## Evidence and policy
- PortAudio callback constraints: https://portaudio.com/docs/v19-doxydocs/writing_a_callback.html
- JUCE graph rebuild ownership: https://docs.juce.com/master/classjuce_1_1AudioProcessorGraph.html
- JUCE suspension yields empty buffers rather than blocking: https://docs.juce.com/master/classjuce_1_1AudioProcessor.html
- JACK latency management: https://jackaudio.org/api/group__LatencyFunctions.html

Separate authored metadata, PCM topology, device binding, and output permission. ADD/RENAME/REMOVE logical output definitions are control-only, with a copy/validate/commit of the accepted registry. Remove still rejects referenced ports. Bound-but-unused removal cannot energize any destination. Preserve accepted epoch, PCM/roster/logical revisions, bindings, FX owners and operator STOP/MUTE/PANIC. No vendor inventory or render permit is needed on this path. UI rechecks the exact accepted snapshot and keeps physical BIND/UNBIND/ASSIGN gated. No change in physical clear behavior.

## Qualification
Source invariants checked against staged tree; new native PCM regression checks bound rename, add/remove, stale revision, referenced removal, physical operation rejection, unchanged PCM and unchanged graph/roster identity. New source contract checks UI and native dispatch ordering. Integrated Windows/Chromium qualification of this change is pending. Do not conflate baseline FAT with this candidate.

## Remaining audit priorities
1. Live external assignment/bind: derive affected destination delta against admitted inventory, preserve shared alias references and reserved MAIN/MONITOR pins, local fade only; prove no unintended rearm on stale epoch and that PDC/history is unchanged. Do not simply remove existing physical gate.
2. Trace synchronous retirement callers in DynamicNativeSessionPublisher (250 ms bounded waits); prefer existing begin/poll/resume transaction for eligible live edits. Preserve cancel, late-gate and rollback behavior. Audit the two 50-iteration render-permit waits in legacy rack/session capture; never move arbitrary vendor calls to audio thread.
3. Production isolated hosting parity and hard-hang coverage: editor, restore, automation, worker failure and device changes, low-spec load; leave opt-in until qualification. Distinguish lost physical endpoint from plugin failure. Verify actual ASIO/Waves hardware and measure PCM continuity and callback deadlines.

## M2 — individual external destinations
Reuse the existing atomic external target and 64-sample audio-owned transition for an explicit ASSIGN to one external channel or BIND/UNBIND of a port with zero or one external reference. Stage projection and verify live callback pin layout and exact epoch/revisions first. Publish only the confirmed target; preserve other assignments and per-channel authorization, including dormant ones. No graph rebuild, DSP owner replacement, PDC reset or MAIN/STREAM gating. The UI admits the same scope and asks for destination confirmation. Shared-port BIND/UNBIND and MAIN/MONITOR physical changes remain disarmed-only. New live destination operations reject a held driver or pending native bus proof. No fresh physical PCM proof is synthesized by the CONTROL ACK. C++ tests cover live rebind, unchanged MAIN, invalid MAIN pair, shared alias assignment, rejected shared unbind, clear, and local unbind. Qualification on exact new HEAD is required.
