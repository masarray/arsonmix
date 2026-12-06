# Krenyess Vocal — Post-Sum Silk

Owner audition: S remains sharp; keep Krenyess airy and fresh. Owner correction: Smart De-Esser belongs AFTER the dry/wet sum for a natural coherent result. Supersedes the unmerged Source Silk input+wet proposal in PR #1095.

Profile 9 (AVRB v10, same state size) inherits Fresh Air 8 except the dedicated de-esser placement; only Krenyess factory ID0 opts in. All scalar controls, wet shelf, near/late geometry, width, wet duck and FDN remain unchanged. Profiles 0–8 and saved legacy states retain their existing PCM; no automatic migration.

One stereo-linked unity-peak 7.2 kHz Q1.5 bandpass per channel supplies both detector and subtractive correction on the FINAL PCM sum, after Width, return gain, and dry/wet gains. 1.5 ms sense / 1.2 ms attack / 55 ms release, bounded depth .62*Duck/(.10+Duck), default .28 Duck gives up to ~5.3 dB center reduction for dominant esses. No new lookahead, delay, callback allocation or permanent HF cut. Profile 9 bypasses the legacy wet Silk de-esser at steady state; only the existing 45 ms profile transition crossfades placement. Wet coloration and ordinary presence duck remain unchanged. Exact cold Mix0/Duck0 endpoints; low-Mix correction fades smoothly, no global bus processing. Wet-return mode processes its own output only; an external dry channel is not in that processor's scope.

Targeted tests: mixed body/ess/upper air, independent final-PCM guard reference before delayed wet, pure wet identity, delayed wet ess, source-excitation invariance via profile change before first reflection, cold endpoints, transition and state persistence. FAST exact-head admission only; physical audition remains necessary.
