# OPTIC creative voice candidate — admission contract

Design reference: https://www.figma.com/design/qL58SRI8xLHzdL5TS42giJ?node-id=3-210 and interaction frames 16-248, 16-897, 17-635.

This isolated source candidate reuses HarmonyLiveRenderer in aligned shift mode, without altering the existing engine. 18 stable factory IDs; Banana Crew starts at +6 st with experimental formant target. The FX stage implements ring modulation (not a true vocoder), soft drive, band coloration, low-pass, sample hold, amplitude modulation and smoothed two-tap feedback ambience (not a full reverb). All acoustic values are provisional. No AI, network or GPU. Surprise supports transactional audition, retry, keep/discard and per-module locks while preserving mix and output. Not registered in the production picker; no claim of VST3, native editor, voice likeness, real-time CPU or host qualification.

References: Accusonus three macro workflow (https://www.audiotechnology.com/gear/software-plug-ins/accusonus-voice-changer); Little AlterBoy independent pitch/formant and drive/mix (https://www.soundtoys.com/product/little-alterboy/); Pitch Monster granular/formant/vocoder (https://deviousmachines.com/product/pitchmonster/); Voicemod favorites/VoiceLab/quick triggers (https://support.voicemod.net/hc/en-us/articles/360014369639-VoiceLab-How-does-it-work).

Admission gates:
1. Replace or qualify existing 40 ms aligned shift latency against target <=10 ms; measure actual end-to-end latency and CPU, don't conceal by reporting zero. Preserve aligned dry/wet and bypass.
2. Recorded male/female speech/singing/laughter corpus, per-preset blinded recognition and level-matched reference A/B. Banana Crew primary release gate; perceptual closeness, no claim of identical voice across sources. Test consonants, octave tracking, sibilants, transitions, silence, clipping and aliasing. A true vocoder, independent formant control and calibrated environments still need qualification/implementation.
3. Native JUCE processor, host parameter/state codec, graph ownership/ACK, editor lifecycle and automation, preset recall and A/B/undo, favorites/search/custom storage, quick buttons/keybind/momentary override. Keep Doto Black embedded with license. Actual signal telemetry via bounded lock-free transfer; local RMS/peak-driven core/bloom, 30–60 Hz adaptive rendering; no GPU/AI requirement.
4. Windows build and ArSonMix/VST3 host PCM regression, physical live FAT. Until then do not expose FX in production or distribute binaries.

Expanded Figma views: [factory library](https://www.figma.com/design/qL58SRI8xLHzdL5TS42giJ?node-id=20-734), [performance pads](https://www.figma.com/design/qL58SRI8xLHzdL5TS42giJ?node-id=20-999), [Surprise locks](https://www.figma.com/design/qL58SRI8xLHzdL5TS42giJ?node-id=20-1170). These are visual states, not runtime wiring.
