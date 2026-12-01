# Signalsmith libraries vendored for ArSon Player M2

This directory contains version-pinned upstream C++ files for
worker-thread pitch/time stretching. Both projects are MIT licensed; their full
licenses are included next to these headers. No runtime download, Python package,
additional audio callback, or network operation is used by ArSonMix.

| Component | Exact upstream commit | Included files |
| --- | --- | --- |
| Signalsmith Stretch (version 1.3.2) | `88061fd4eda56a2353c5d65c74aa3f4ccf76f9da` | `signalsmith-stretch.h`, `LICENSE-STRETCH.txt` |
| Signalsmith Linear | `7bb1c8f36794d6980080ce817c91f8da8fe56a66` | `signalsmith-linear/stft.h`, `signalsmith-linear/fft.h`, `LICENSE-LINEAR.txt` |

Upstream sources:
- https://github.com/Signalsmith-Audio/signalsmith-stretch
- https://github.com/Signalsmith-Audio/linear

Linear remains unmodified. Stretch has one local opt-in integration patch: `process(..., bool silenceShortcut=true)`; KeyControl passes false to retain the continuous STFT clock, while all existing Player calls retain the upstream default. No spectral math is changed. Integrator controls, DSP lifecycle,
stereo processing, independent tempo, tests and realtime-boundary invariants are
in `engine/player/PlayerPitchTempoProcessor.h` and
`tests/player_pitch_tempo_test.cpp`.

**Product boundary:** Player uses its decoder worker as before. KeyControl has a separately tested, unregistered live-insert candidate. No production callback admission is implied.

KeyControl-only candidate additionally enables `setPhaseRefinedPeaks(true)`: stable peak phase advance refines the frequency estimate within its original peak region, with centroid fallback. Defaults unchanged. This is a local candidate DSP math change, subject to pitch, musical, allocation and Player nonregression gates; not an upstream claim.
