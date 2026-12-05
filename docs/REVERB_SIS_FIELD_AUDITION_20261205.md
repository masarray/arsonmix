# Reverb-Sis — FIELD listening acceptance

Integrated source baseline: c42e7848a8e92774993965c04777532b23ae6bf9, merged PR #1066. This FIELD snapshot adds only this audition guide; no change to DSP, mixer, GUI, or saved state. Owner requested portable test artifact, not a public release or installer. Use the existing explicit FIELD workflow, BUILD_TESTING=OFF, real ARMixConsole, verified artifact provenance. No duplicate native/FAT.

## Listening procedure

1. Use a separate portable folder and back up existing Shows. Keep monitoring level low at first; use headphones to avoid acoustic feedback. Select the correct existing ASIO device and verify dry input before enabling Reverb-Sis. Start at the same sample rate/buffer as normal karaoke use (e.g. 48 kHz/64 or 128 samples if already stable).
2. Recall the factory preset by name (old saved instances retain their stored settings). Test Krenyess Vocal, Sweet Karaoke, Crisp Pop Plate, Album Ready Vocal, Album Ready Pop and Angelic Vocal. Compare bypass/active at matched perceived level using the same sung phrase: sustained vowel, soft breath, bright consonant, strong S, abrupt stop. Check body, air, smooth consonants, tail density and natural bloom; no sharpness, pumping, metallic ring or dry thinning. Check mono as well as stereo. Do not change several parameters simultaneously when reporting a finding.
3. Recall Master Ceremony. Speak a close-mic phrase at normal and louder levels, include plosives and S, then stop. The new preset is short low-level Chamber, not a dry EQ or broadcast compressor. Confirm direct speech stays clear and centered, without boxy reflections or audible lingering echo. Compare bypass and MC at matched level. If the new MC is too dry, test Mix 7.5%, 10%, 12% individually, keeping other parameters fixed; do not treat a higher Mix as objectively better.
4. Switch between MC and singing presets with monitoring at a safe level; check for transient clicks, stuck tails, UI/readback mismatch. Save a custom preset and reopen the editor/Show; verify values and sound retained. Note device, sample rate, buffer, actual build SHA, peak level, preset and exact reproduction steps for any issue.

## Evidence and limits

Prior exact-source FAST CI #47508598763 passed MC synthetic phrase A/B, 192 insert/headroom cases, 12 partition cases, 36 Smart Silk and 6 simultaneous vowel/ess cases, 24 spectral probes, 27 mastering measurements and 3000 automation blocks. At 48 kHz MC wet energy -12.251 dB and gap -18.916 dB relative to prior preset; no additional dry latency. Synthetic evidence does not establish singer preference or microphone/room quality. FIELD verifies a real executable and source/GUI manifest; it does not claim full CTest, physical FAT or public release.

**Acceptance:** actual audition pending. Record listening observations against the exact FIELD artifact before further DSP tuning.
