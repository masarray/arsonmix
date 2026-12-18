# VST3 state: Copy, Save, recall

VST3 defines complete project and preset state as processor **and** editor/controller state. JUCE's VST3 state adapter writes both opaque streams and restores both. An editor being open is not a reason to block Save: the worker already serializes the request on the vendor message thread; the separate PCM path keeps its own ownership.

ArSonMix's explicit Save Mixer, Save Track Package, Save FX (single/rack), and in-app Copy share the fresh, one-use isolated-state receipt. Its revision must still match the current controller and worker. Other editing, a worker fault, a changing device or latency measurement, an expired receipt, or an unqualified legacy in-process vendor are not silently treated as current state. The explicit recovery copy remains separately labelled and never overwrites a full project.

Right-click an FX slot and select **Copy FX settings**. Right-click the destination rack and select **Paste FX settings (add FX)**. Clipboard is one in-app binary FX state, not the system clipboard, and does not capture channel change or replace existing FX. The qualified factory restores a new independent instance, and the existing channel-local graph publisher confirms the commit. As for an imported FX, destination admission and latency checks still apply.

References: [Steinberg persistence](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Persistence.html), [Steinberg processing and threading](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Processing.html), [JUCE VST3 state adapter](https://github.com/juce-framework/JUCE/blob/91ad83ae34a81e0833b1a2b0866f54846370ae53/modules/juce_audio_processors_headless/format_types/juce_VST3PluginFormatImpl.h).
