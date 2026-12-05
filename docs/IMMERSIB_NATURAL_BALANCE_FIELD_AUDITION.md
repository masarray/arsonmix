# ImmerSIB Natural Balance: private FIELD audition

**Evidence baseline:** `403ec857ebc080299a4d43a591425f0b36fa28bd` Main, the actual
P102.3 branded post stage. This is a development candidate for the owner's
harsh-presence report, not an approval to update Beta.1 or a mastering standard.

## Narrow change and safety

The approved P102.3 stereo post-EQ combines a +3.3 dB shelf at 3.24 kHz,
a +0.75 dB bell at 5 kHz, and a +1.35 dB bell at 10.5 kHz in addition to
the pre-existing mid/body filters. At low level, the actual cascaded
EQ measured about +2.86 dB at 4.46 kHz and +2.91 dB at 5 kHz. This is one
plausible contributor, not a headphone-dependent harshness diagnosis.

The candidate stays at the same post-stage location and uses the same
shared linked sample-peak guard and mix smoothing. Four common L/R
sections replace seven, combining the body and separation bands into
230 Hz / +4.70 dB / Q 0.90, moderating presence at 1050 Hz / +1.65 dB /
Q 0.90, using a 6500 Hz / -1.65 dB / Q 2.10 dip and a gentler 3800 Hz /
+2.6 dB shelf. Dry-only PCM is unchanged. At partial Mix, the post EQ colours the
summed ImmerSIB render just like P102.3; it is not a wet-stem solo EQ.
No change to stage coordinates, HRIR, room, reflection
length, delay line, stereo topology, GUI, preset IDs or IMRS state. The
same filter transfers both ears; it does not guarantee unchanged
personal externalization or an objectively better mastering sound.
Quiescent **EQ** reset only clears its bounded state once (rather than on
each room-off sample); no new sleep threshold, allocation or PDC.

Private candidate headers live outside the pinned public source directory.
Only trusted untagged Windows x64 MSVC FIELD app targets select the new EQ
with a single target-wide first include; trying the include after the
engine is a compile-time error. The included approved class is unchanged,
the temporary alias is discarded immediately, and non-ImmerSIB SonKu does
not exercise this post-EQ. The public 30-file source lock and attestation
are unchanged; release/tagged/FAT/test configurations cannot enable the
new profile. The packaging cache and actual compiled PE marker must agree.
The package explicitly records
`immersibAcousticProfile=NATURAL_BALANCE_PRIVATE_FIELD_AUDITION_V1` for
this audition or `P102_3_OWNER_APPROVED_REFERENCE` otherwise. Private
builds containing the audition are not appropriate for publication.

## Local exact-source results

- Actual no-JUCE full-render regression passed at 44.1/48 kHz, all seven
  scenes; output exactly matched candidate EQ composed over the actual
  unchanged pre-EQ renderer and matched across 128/256 partitions. Dry
  and room-off remained identical, mono polarity and linked ratio were
  exact within stated tolerances, asymmetric peak stress stayed below
  the existing sample cap. Ordinary SonKu full-profile PCM remained
  bit-identical across 589,824 bytes; verified separately from candidate
  ImmerSIB output within the mixed-product executable.
- 48 kHz full scene-2 PCM vs P102.3: -0.024 dB at 53 Hz, -0.077 dB at
  227 Hz, -1.410 dB at 4451 Hz, -1.701 dB at 6217 Hz. Left-right level
  ratio stayed within 0.001 dB and relative phase was verified
  on those tones. EQ-only 10–16 kHz still
  has +2.3 to +2.6 dB absolute gain despite the lower stacked boost.
- Synthetic matched input measured -14.04 versus -14.53 LUFS before
  matching. Constant gains (no compressor/matching envelope) yielded
  -18.00 versus -18.01 LUFS; measured true peaks -7.67/-7.53 dBTP.
  This is not a promise of universal mastering true-peak compliance.
- EQ work: 14 to 8 biquad evaluations per stereo sample. Matched 48 kHz
  local EQ-only timing, seven order-alternating trials: 0.6065 median
  candidate/reference ratio (~39% less EQ time). Same-input full engine
  on the Linux test runner at 48k/256, one instance: 605.65 to
  597.24 μs median p50; 4 instances: 2467.12 to 2466.22 μs. p99 noisy;
  no material general performance or Windows ASIO claim.
- Filter and measurement references: RBJ [W3C EQ Cookbook](https://www.w3.org/TR/audio-eq-cookbook/);
  [ITU-R BS.1770](https://www.itu.int/rec/R-REC-BS.1770) for level-match
  measurement and true-peak distinctions, not a preset recipe.

Run `python tools/immersib_natural_balance_candidate_gate.py` (Linux
G++/CMake) to reproduce synthetic gates. `--export <directory>` writes
raw stereo float32 48 kHz A/B samples for level matching with e.g. FFmpeg.
Use the same track, level-match, keep added external PEQ off, and compare
P102.3 and the candidate on the same scene. Listen for S/T and cymbal
harshness, lead center, bass, mono fold and rear depth; assess headphones
and monitors separately. Native Windows packaging, physical low-spec
callback headroom and listening approval are follow-up gates.
