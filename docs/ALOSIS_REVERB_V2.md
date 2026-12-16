# Alosis Reverb V2 — vocal insert
Alosis is an additional native ArSonMix insert. It does not migrate Reverb-Sis,
change its factory programs, or replace its legacy return. The Alosis state and
user presets use their own identity. A standalone VST3 is not included.

## Tuning provenance
The [owner-auditioned SonKuPik K500 D2R Golden #41](https://github.com/masarray/k500/blob/165faeb8ac91472f155070531bc0e274f42baca8/docs/GEN5_D2R_PRIMARY_BANK_2026-10-29.md)
is the reference. The checked-in 1,144-byte file has SHA-256
`465c077d654ca0100156ccfafbf29f8bdb59af37a7dcc2633a8a56dc6552864a`.
Reverb: Level 92, Direct 100, HPF 388 Hz, LPF 16 kHz, decay 2,880 ms, predelay
75 ms. Echo is separate: Level 89, Repeat 10, Direct 100, left Delay 207 ms,
right +40%, left Predelay 51 ms, right +15%, HPF 477 Hz, LPF 12 kHz.
These percentages are K500 protocol controls, not linear plugin gain.
K500 windows are a control surface, not source for its hardware reverberator;
the adaptation does not claim impulse-response, gain, EQ, or sonic identity.
The Golden Bloom program uses the captured reverb timing and band limits
with independent insert gain. Discrete echo, K500 output routing and its
device EQ are deliberately not embedded in the Alosis default.

Default for general live singing: 46 ms before the tail, 1.80 s decay,
260 Hz wet low cut, 16 kHz wet high cut, restrained early level and stereo
vocal focus. Amount sets effect level, Tail duration, Vocal Space predelay,
Air brightness, Vocal Focus wet ducking. The direct vocal stays at unity
through the normal 0–50% amount range and is not delayed. No delay compensation
samples are reported; the hardware buffer and the deliberate wet predelay
still exist. At higher settings dry plus wet can exceed unity; this insert is
not a limiter. Set normal gain staging before comparing. The original
eight-line tank is reused; the new voicing adds a bounded, DC-blocked second-harmonic particle from wet presence
after the tank, then a linked 7.2 kHz dynamic de-esser on wet only, and suppresses the prior near taps before predelay.
One tank, fixed filter state only, no new audio buffers or callback allocations.
The one-band original implementation borrows the principle (filtered
residue and an envelope-dependent ceiling, not code or full multiband routing)
from [ASKP VST Smart Harmonic Color](https://github.com/masarray/askp-vst/blob/12735bc9588cf9ba89e402cc1a138bba3e6b05ef/qa/SMART_HARMONIC_COLOR_V1.md). See
[Jot and Chaigne, AES](https://aes.org/publications/elibrary/elibrary-page/?id=5663)
for frequency-dependent decay and [Dattorro, JAES](https://aes.org/publications/elibrary/elibrary-page/?id=10160)
for compact reverberator structure.

## Acceptance
Synthetic PCM test: dry exact before predelay / Mix 0, finite decaying stereo
wet, 44.1–192 kHz, consistent across 32/256-frame host partitions. Native tests
cover catalog identity, cross-version state rejection, editor layout and
callback acknowledgment. Real vocal listening at matched levels in headphones
and Windows ASIO is separate from DSP assertions.

## Sculpt EQ native editor

Visual source: [Alosis · Sculpt EQ](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1061-386)
(768 × 482, not the original 660 × 270 FIELD editor). Static chassis pieces are embedded local Figma
assets. Knobs, LCD numbers, spectrum and response are drawn from live state. Neither mockup data nor
a Figma screenshot are used as audio telemetry.

- **BODY / AIR** adjust shelves on the wet return. The five draggable PEQ nodes set bell frequency and
  gain; scroll over a node for Q, or double-click a node to reset it. Keyboard arrows nudge the selected
  band. **OUTPUT** trims the wet return; the dry vocal remains unchanged by Sculpt.
- PRE-DELAY, TAIL, WIDTH and BLEND remain on the original native controls. Presets, edits and saved
  shows use the same acknowledged FX state. v11 Alosis state loads with flat Sculpt; non-flat
  state writes v12. The old Reverb-Sis insert and return do not admit Alosis state.
- For sound and playing feel, post EQ is outside tank feedback. The new shelves/bells and trim add no
  delay line and interpolate validated targets over 8 ms. The airy wet de-esser remains after tonal
  shaping. This is not a claim of 0 ms physical round-trip or equivalent voicing to another plugin.
- Spectrum samples the actual stereo wet contribution only on open-editor demand. Fixed-size atomic
  publication never waits for the editor; FFT and display smoothing run on the UI thread. The
  display refreshes its frequency-to-bin mapping only when the wet tap sample rate changes. Silence
  is not replaced by an animated reference curve.
- Power is the mixer insert's existing accepted bypass. Resize using S / M / L (80% / 100% / 120%):
  the aspect ratio stays fixed and the last intentional scale is stored as a local editor preference,
  not in the mix or preset. Opening on a smaller monitor temporarily clamps the window without
  overwriting the stored preference.

Primary references: [FabFilter Pro-R 2 Post EQ](https://prod.fabfilter.com/help/pro-r/using/postEQ),
[wet analyzer pattern](https://prod.fabfilter.com/help/pro-r/using/spectrumanalyzer), and
[JUCE resize constraints](https://docs.juce.com/master/classjuce_1_1ComponentBoundsConstrainer.html).

## Vocal bank and phrase-aware wet return

The native catalog has 15 voices. Existing IDs remain stable; saved projects
carry the actual coefficients/values rather than reapplying the factory bank.
Default keeps its live timing (46 ms / 1.80 s) and now opens with a shaped
tail. The original K500 Golden Bloom remains selectable; K500 Air Bloom is
its separately voiced companion (75 ms / 2.88 s, 388 Hz / 16 kHz wet edges).
The ducking refinement applies to all Alosis instances, including restored
ones, but not to Reverb-Sis.

| Preset | Predelay / Tail | Starting use |
|---|---:|---|
| Default | 46 ms / 1.80 s | General singing, warm foundation and clear top |
| Stage Air | 27 ms / 1.10 s | Fast phrasing and live monitoring |
| Velvet Plate | 43 ms / 1.62 s | Rounded close lead vocal |
| Crisp Pop | 39 ms / 1.42 s | Most forward top in the measured bank |
| Warm Chamber | 29 ms / 1.30 s | Acoustic and lower-register vocals |
| Silk Air | 58 ms / 2.35 s | Airy ballad without boosting the ess band directly |
| K500 Air Bloom | 75 ms / 2.88 s | K500-derived timing, clearer midrange |
| Open Hall | 66 ms / 3.10 s | Long sustained lines and open backing |

The tonal hierarchy is localized warmth around the wet low shelf, broad
subtraction in the box/presence region, and an air lift after the harmonic
color. A narrow dynamic wet de-esser follows the EQ, not a blanket treble cut.
Broadband ducking is applied once to the complete wet contribution instead
of also ducking the late leg. The stereo-linked detector uses a soft knee
and 9/105 ms attack/release time constants; the broadband gain floor is
0.62 at maximum focus, not a gate. Existing selective presence ducking is
retained. No second tank, lookahead, audio worker, or latency is added.
Moving one EQ control recalculates only its own section; unaffected ramps
and filter state are left running.

The production wet tap is used in the 48 kHz deterministic simulated-phrase
A/B. Against the same room with flat Sculpt and ducking disabled, across
the refreshed Default and seven new presets the probed wet body region
(180/230/270 Hz) changed −1.08 to +0.13 dB, tested mid frequencies
(420–1800 Hz) −4.38 to −2.38 dB, and air (8.5–12 kHz) +0.60 to +2.02 dB.
Separately, enabling each preset's Vocal Focus lowered wet level by about
0.92–1.56 dB during this phrase and left it within 0.15 dB of the same preset
without ducking at 280–430 ms after the phrase. These are particular PCM
stimuli and sampled bands, not independent proof that every vowel is
ring-free or that real singers prefer every preset. Compare level-matched
headphone/IEM vocal takes (quiet, held, loud/sibilant) before acoustic signoff.

Design references: [FabFilter Pro-R 2](https://www.fabfilter.com/help/pro-r/using/overview)
for separate wet voicing and ducking; [Valhalla Plate](https://valhalladsp.com/shop/reverb/valhalla-plate/)
for distinguishing bright dense plates from darker profiles; and
[Dattorro](https://aes.org/publications/elibrary/elibrary-page/?id=10160)
for economical reverberator topology. These informed choices, not claims of
copied responses or sonic equivalence.

LCD values use bright dot-matrix ink over black glass at every window scale.
Hover a knob and scroll without clicking to adjust it. Hover any PEQ point
and scroll to change only that band's Q, or scroll over the Q readout to
change the selected band. Shift + scroll gives finer Q steps. Trackpad inertia
is ignored for these precision edits. Figma shows the visual states; the
native editor handles wheel input and publishes it through the existing
parameter acknowledgement path.

### Forward vocal audition bank

Three new factory options sit above their usual-workflow equivalents in
wet level; the first 12 entries, Default included, are unchanged.

| Preset | Blend / predelay / decay | 48 kHz simulated wet lift |
|---|---|---|
| Velvet Lift | 27% / 47 ms / 1.92 s | +1.98 dB vs Velvet Plate; fuller body |
| Neon Plate | 28% / 46 ms / 1.70 s | +2.02 dB vs Crisp Pop; more air |
| K500 Spotlight | 30% / 75 ms / 2.88 s | +3.06 dB vs K500 Air Bloom; deeper mid relief |

These are RMS comparisons of the actual wet return over the same test
phrase plus 0.5 s, with each preset's Vocal Focus engaged; they are not
loudness targets. Keep headroom on combined dry and wet. These presets
reuse the same de-esser, real-time tank, and ducking with no extra delay
or worker. Audition the working and forward sounds with gain matched
before choosing a general default.

Width uses electric lime while Air stays violet. The JUCE renderer keeps
the static metal at 2× in its shared cached surface, then overlays a
small gradient lens and a thicker dot-matrix path. The analyzer's clipped
repaint does not rebuild the inspector's LCD geometry. This follows JUCE's
[clip-region](https://docs.juce.com/master/classjuce_1_1Graphics.html) model
without adding a full-window blur or switching the application renderer.


### Sculpt EQ native geometry

[Figma master 1159:2](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=1159-2), 768 × 482. Save, Power and Close use the same 35 × 29 lens; state and glyph still distinguish them. BODY, AIR, PRE-DELAY and WIDTH use 78 px controls; TAIL uses 106 px. The renderer draws the value arc, then the short contact shadow, then the stationary metal PNG with its baked notch removed; the value is shown only by the glowing arc/tip. Standard readouts are 76 × 22 with fixed side padding; TAIL is 88 × 24. Values, EQ curve, and wet spectrum still come from real settings/signal, never from the artwork. The packaged Windows FIELD visual probe captures the actual editor through the fixed S/M/L keys (80%, 100%, 120%) without opening an audio device. The chosen scale persists; the host caps the displayed scale only if the available workspace is too small. There is no drag-grip or decorative trim line at the bottom edge.

## Karaoke program (opt-in)
The Alesis [MicroVerb 4 reference manual](https://www.alesis.com/rscdn/981/documents/microverb4_manual.pdf#page=28)
establishes the combined delay/reverb and musical tap approach; the timing
policy below is original, not a claim to reproduce Alesis hardware. The
[TC2290 dynamic-delay design](https://www.tcelectronic.com/en/products/0815-aak)
is a reference for reducing audible repeats during a performance.

Select **Karaoke** in Alosis's preset selector. The two controls are Decay and
Brightness; the wet spectrum and echo interval remain visible. A dedicated
versioned mode bit survives editing, Save and Open. Old factory slots and
sessions remain reverb-only. Existing settings and other FX are not migrated.
At 2 s decay, the plate starts at approximately 44 ms. A stable 120 BPM on
the existing MUSIC source yields a 375 ms dotted-eighth echo; without a
verified tempo the 2 s program uses a 440 ms interval. A briefly lost clock
does not jump the echo. New intervals crossfade at the wet taps. Decay sets
the echo feedback envelope as well as plate decay; the echo does not add the
plate pre-delay to its first tap. Repeats are band-limited, cross-fed L/R and
ducked by dry vocal activity at their return. A small post-duck feed puts
those repeats inside the same plate; no signal returns from the plate to the
echo loop. The new bounded buffers are prepared only for Alosis, never in the
callback. Existing dry processing and zero host latency are unchanged.

Karaoke PCM assertions cover exact unbuffered dry at Mix 0, both timing
modes, stereo tap order, wet duck, 64/257-sample partition equality and
four sample rates. Final vocal character still requires matched-level
listening in Windows on actual microphone recordings.
