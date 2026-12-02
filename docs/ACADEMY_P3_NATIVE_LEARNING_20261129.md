# P3 native learning media — 29 November 2026

## Published scope
- Three dry/processed pairs rendered with shipping C++ cores: ChannelCompressor, Anti Noiz ManualExpander only, ContinuousDelayCore. Synthetic source; no installed-host/human-vocal claim. 16 kHz PCM16, 3 s, unchanged dry gain, no normalization.
- 20 s silent 640x360 actual-screenshot slideshow (not live interaction recording), localized WebVTT and transcript. Four genuine checked-in screenshots. FFmpeg is a capture-time dependency only.
- Two native .smix sessions written, read and loaded by Windows native test target. Unbound logical workspace, MAIN muted, no external plugin or stored processor state; compressor reference is a planned insert. No public installer compatibility claim.

## Provenance and reproduction
All nine assets carry size/SHA-256/source/run/job in site/academy-native/manifest.json; Pages verifies hashes and WAV shape before publish and never runs C++/FFmpeg. Source generation commit fd0060be1ea6e0287da93ca6acf4ffb59307a569 includes the temporary developer-only CMake target and read-only workflow. CI run 46228197428: all DSP jobs and native Windows session job PASS; video failed only due to missing ffmpeg. Corrected video workflow at 82ee2a75b4b68e7afd6f2c36f3fb5c7f9103218f, run 46228403960, video PASS. Media imported via bounded base64 from job logs, checked at site build. Reproduce with pinned source checkout, g++ -std=c++20, tools/academy/render_audio.cpp and the native target ARMixAcademySessionExport; video with tools/academy/render_video.py and FFmpeg. Source history preserves the exact temporary target and job. No continuous capture jobs needed for routine public builds. Never treat a successful codec roundtrip as installed Windows hardware FAT.

## Limits
Wet-return-specific editor screenshots remain P1 capture follow-up. Video is a screenshot walkthrough, not full live tutorial recording. No real vocal recording or public release-specific .smix FAT. No engine, native UI or packaging changes in the publication diff.

## Closeout qualification (29 November 2026)
- Wet-only registry screenshots: exact source 89454bb49a18f81d124d7f0d860c0d820e8ac7a8, Windows CI run 46231008771 job 141246561895. Reverb-Sis Return title and locked wet-only control verified; Vocal Delay Return processor registry and bypass-to-silence verified. Vocal Delay uses the same faceplate as insert; no fabricated title or native-host screenshot claim. Both original JPEGs have recorded SHA-256 and dimensions.
- Actual Chromium WIRE interaction recording: source a3963e4cf93795378a78a1506e1d6f77fc8009f4, run 46231107056 job 141246871446. 18.125 s, 1280x686, 221970 bytes. The real assembled preview was served locally and operated using actual mouse/key controls. Explicitly no installed-host, hardware or PCM claim.
- Both published sample bytes verified with the Windows codec and workspace from v0.5.0-alpha.33, 213d2a4b861cd592c41c3ce6a4b318bf347b9e7b, run 46231008771 job 141246562061. Exact SHA-256 matched. This is source-tag compatibility, not an installed-binary FAT. Temporary capture workflows and CMake target remain in source history only.
