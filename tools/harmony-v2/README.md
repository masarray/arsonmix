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
delayed stereo dry path with wet; Output Gain trims both. PDC is a provisional 50 ms,
selected to support the 65 Hz source floor and .5× backing ratio at every supported rate.

At repository root:

```sh
for test in verify_scale verify_pcm; do
  c++ -std=c++20 -O2 -Wall -Wextra -Werror -Iengine/builtin_fx/harmony_v2 \
    "tools/harmony-v2/$test.cpp" -o "/tmp/arsonmix-$test" &&
    "/tmp/arsonmix-$test" || exit
done
```

Integration remaining: bounded live pitch detector and accepted settings snapshot,
JUCE processor/registry and session ownership, PCM telemetry to approved HARMONY
waveform/editor controls, latency compensation in the actual mixer, Windows FIELD,
vocal A/B and physical CPU/latency. The constant catalog identity is reserved in code.
The FX is not advertised in the picker at this stage.
