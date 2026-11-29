# P3 native learning media — 29 November 2026

## Published scope
- Three dry/processed pairs rendered with shipping C++ cores: ChannelCompressor, Anti Noiz ManualExpander only, ContinuousDelayCore. Synthetic source; no installed-host/human-vocal claim. 16 kHz PCM16, 3 s, unchanged dry gain, no normalization.
- 20 s silent 640x360 actual-screenshot slideshow (not live interaction recording), localized WebVTT and transcript. Four genuine checked-in screenshots. FFmpeg is a capture-time dependency only.
- Two native .smix sessions written, read and loaded by Windows native test target. Unbound logical workspace, MAIN muted, no external plugin or stored processor state; compressor reference is a planned insert. No public installer compatibility claim.

## Provenance and reproduction
All nine assets carry size/SHA-256/source/run/job in site/academy-native/manifest.json; Pages verifies hashes and WAV shape before publish and never runs C++/FFmpeg. Source generation commit fd0060be1ea6e0287da93ca6acf4ffb59307a569 includes the temporary developer-only CMake target and read-only workflow. CI run 46228197428: all DSP jobs and native Windows session job PASS; video failed only due to missing ffmpeg. Corrected video workflow at 82ee2a75b4b68e7afd6f2c36f3fb5c7f9103218f, run 46228403960, video PASS. Media imported via bounded base64 from job logs, checked at site build. Reproduce with pinned source checkout, g++ -std=c++20, tools/academy/render_audio.cpp and the native target ARMixAcademySessionExport; video with tools/academy/render_video.py and FFmpeg. Source history preserves the exact temporary target and job. No continuous capture jobs needed for routine public builds. Never treat a successful codec roundtrip as installed Windows hardware FAT.

## Limits
Wet-return-specific editor screenshots remain P1 capture follow-up. Video is a screenshot walkthrough, not full live tutorial recording. No real vocal recording or public release-specific .smix FAT. No engine, native UI or packaging changes in the publication diff.
