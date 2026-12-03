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
for test in verify_scale verify_pcm verify_live; do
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

Remaining: JUCE executable runtime and graph/session round trip, approved waveform
telemetry and editor, factory/user preset UX, end-to-end PDC/bypass qualification,
Windows FIELD, vocal A/B and physical CPU/latency.
