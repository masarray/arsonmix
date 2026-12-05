# Reverb-Sis — Beautiful to Listen, Addictive to Sing

Owner contract: ordinary insert is the primary singer workflow. No external return required, no dry delay for acoustic predelay, no additional thread, FIFO, lookahead, allocation or FDN expansion. Existing return identity is hidden from picker but retained for legacy restore and existing routing macro compatibility. No automatic session rewiring. Baseline cc1e1b3fda62e3e5e1ea16a955424381c01f300b.

## Audit and implementation candidate
- Existing current-sample dry anchor and independent wet summing already meet the algorithmic architecture; explicitly report zero latency from native prepare. Host/interface latency is separate and not claimed zero. Do not use JUCE DryWetMixer wet latency compensation for intentional acoustic predelay.
- Append profile 6 (AVRB version 7) and preset ID 19 Angelic Vocal; profiles 0–5 and factory IDs 0–18 remain unchanged, default remains Krenyess Vocal pending physical acceptance. Old state reader retained; old binaries cannot read new profile 6. User preset schema accepts 6. No GUI geometry changes.
- Smooth profile transition on existing 45 ms morph. Reduce correlated near return contribution (65% to 19.5%), preserve earlier support; lower shared wet duck amount to 55% and late duck coefficient from .8 to .35. No automatic makeup. Existing linked detectors and user controls retained. One causal 350 Hz side lowpass attenuates low wet side only; no change to mono mid/dry, no new widening or polarity flip. Not a universal phase cancellation guarantee: wet reflections can interfere with direct signal at individual frequencies. Preserve exact 0% dry and 100% wet endpoints.
- Initial preset is a hypothesis inspired by owner sonic target, not extracted IR nor human listening result. Do not change FDN density or feedback gain until measured bottleneck.

## Qualification
Added portable real-engine dry/wet reconstruction, cold onset/polarity, exact in-place irregular partition, nominal voiced mono retention and wet energy gates at 44.1/48/96 kHz. Native state roundtrip/profile acceptance and legacy hidden registry tests extended. Wet return immunity test includes profile 6. Existing legacy fingerprints remain. Gate thresholds are engineering proposals, not measured results. CI, measured CPU p50/p99 relative to profile 5, impulse/swept-sine frequency and phase/mono metrics (including full mix range and automation), matched level blind male/female vocal corpus, real Windows ASIO monitoring and singer acceptance are required before default change or release. Use actual dry reference and isolated renders, do not infer IR from a mastered mix. No public reference WAV copied to repository. No changes to PDC graph, device or release workflows.

## References
- https://valhalladsp.com/2021/09/22/getting-started-with-reverb-design-part-2-the-foundations/ — early/late networks and damping.
- https://valhalladsp.com/2010/06/07/diffusion-vocals-and-real-rooms/ — transient coloration and diffusion.
- https://valhalladsp.com/2011/05/02/valhallaroom-the-high-level-sliders/ — acoustic predelay.
- https://www.fabfilter.com/help/pro-r/using/decayrateEQ — separate decay shaping from post EQ.
- https://docs.juce.com/master/classjuce_1_1AudioProcessor.html — host latency contract.
- https://docs.juce.com/master/classjuce_1_1dsp_1_1DryWetMixer.html — compensation is for processing latency, not acoustic offset.
