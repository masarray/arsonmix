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
