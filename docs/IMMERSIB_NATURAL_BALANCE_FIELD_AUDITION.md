# ImmerSIB Natural Balance V2: private FIELD audition

**Evidence baseline:** `403ec857ebc080299a4d43a591425f0b36fa28bd` Main, the actual
P102.3 branded post stage. This is a development candidate for the owner's
harsh-presence report, not an approval to update Beta.1 or a mastering standard.

## Narrow change and safety

The approved P102.3 stereo post-EQ combines a +3.3 dB shelf at 3.24 kHz,
a +0.75 dB bell at 5 kHz, and a +1.35 dB bell at 10.5 kHz in addition to
the pre-existing mid/body filters. At low level, the actual cascaded
EQ measured about +2.86 dB at 4.46 kHz and +2.91 dB at 5 kHz. This is one
plausible contributor, not a headphone-dependent harshness diagnosis.

V1 still added roughly +2.3 to +2.6 dB in the top octave. V2 keeps
bass/body (230 Hz / +4.70 dB / Q 0.90; 1050 Hz / +1.65 dB / Q 0.90), uses
a broader 5550 Hz / −2.25 dB / Q 1.0 bell for piercing presence and a
9600 Hz / +0.70 dB shelf for restrained air. There are still four sections,
the same on both ears, with the existing linked guard and mix smoothing.
There is no per-ear EQ, new widening or delay. Dry-only PCM is unchanged.
At partial Mix the post EQ shapes the sum, just as in P102.3.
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
`immersibAcousticProfile=NATURAL_BALANCE_PRIVATE_FIELD_AUDITION_V2` for
this audition or `P102_3_OWNER_APPROVED_REFERENCE` otherwise. Private
builds containing the audition are not appropriate for publication.

## Verification and listening

The exact-source harness checks all seven current scenes at 44.1/48 kHz,
both normal and real FIELD include paths, 128/256 partitions, unchanged dry
and room-off PCM, centered mono under a moving mix and linked peak guard.
At selected frequencies it compares the interaural transfer ratio (gain
and phase) and the normalized mono sum with the approved reference. The
normalization separates a new cancellation from deliberate tonal shaping.
No additional differential phase at the tested frequencies is not a claim
that every HRIR, program, speaker chain or listening position is phase-free.

Full scene-2 PCM at 48 kHz relative to P102.3: −4.536 dB at 4451 Hz,
−4.476 dB at 6217 Hz, −4.009 dB at 10243 Hz; bass witnesses at
53/227 Hz changed by at most 0.081 dB at both rates. Relative to the
historical V1 full scene-2 witness, 4451/6217 Hz are another 3.13/2.78 dB
lower. The standalone EQ is approximately −0.27 to +0.57 dB over the
sampled 10–16 kHz points at 48 kHz, rather than V1’s boosted top octave.

The mono/relative phase checks are engineering evidence, not a listening
verdict. Compare matched playback levels and retain short high percussion
transients as well as voice. [ITU-R BS.1116](https://www.itu.int/rec/R-REC-BS.1116)
is a reference for small-improvement listening, not a claim of formal
qualification. The four-section workload does not increase versus V1.
Compare the same scene with P102.3 or the earlier V1 FIELD; keep external
EQ off and check focus and depth in stereo before the mono fold-down.

Run `python tools/immersib_natural_balance_candidate_gate.py` (Linux
G++/CMake) to reproduce synthetic gates. `--export <directory>` writes
raw stereo float32 48 kHz A/B samples for level matching with e.g. FFmpeg.
Use the same track, level-match, keep added external PEQ off, and compare
P102.3 and the candidate on the same scene. Listen for S/T and cymbal
harshness, lead center, bass, mono fold and rear depth; assess headphones
and monitors separately. Native Windows packaging, physical low-spec
callback headroom and listening approval are follow-up gates.
