# M9 public release readiness
Baseline M8 c7c1c81b723ebdc5b466e5d9895a2813b96743a4, AntiVals b7aacb173cc86cdea12c67db41c26e16a89bf2d5. No DSP or visual redesign.

## Acceptance
- Exact-head native probe, full Windows product CTest, release contracts and independently verified portable package.
- Existing spatial FX and approved GUI resource provenance retained.
- Public distribution remains blocked until copyright holder explicitly grants compatible rights for AntiVals source and artwork, and corresponding source/notice obligations are reviewed. No license is inferred from repository visibility or shared ownership.
- Physical ASIO: 48 kHz / 64,128,256 frames; 44.1/96 kHz where supported; two independent vocal inserts; manual and Follow Music, source loss, bypass, editor reopening, session recall, 15-minute soak. Record driver, device, actual buffer size, dropouts and latency. No fabricated measurements.
- Professional vocal listening remains pending. Compare same recorded vocal, level matched, correction active vs bypass; check attacks, vibrato, sibilants, register transitions and sustained notes.
- Native MIDI is not supported in this candidate; document rather than silently promise it.
- Keep public release and merge separate from qualification. Owner-local package only; CI uploads evidence, not combined binary.
