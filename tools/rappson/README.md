# RappSon native optical UI — M2a

Isolated native JUCE GUI preview for RappSon, based on the approved Figma 860 × 510 chassis. This is not a VST3, does not process audio, and does not register with the ArSonMix mixer. SonRapTune is separate and untouched.

Design: https://www.figma.com/design/7s1p88PYLWreS4sOhpzYOK?node-id=26-370

## Build and test
```sh
cmake -S tools/rappson -B build/rappson-model
cmake --build build/rappson-model --config Release
ctest --test-dir build/rappson-model -C Release --output-on-failure
cmake -S tools/rappson -B build/rappson-ui -DRAPPSON_BUILD_PREVIEW=ON -DJUCE_ROOT=/path/to/JUCE
cmake --build build/rappson-ui --config Release --target RappSonPreview
```
JUCE 8.0.15+ follows the host repository. To reproduce the Figma LCD typeface pass a locally obtained, licensed Digital Numbers TTF via -DRAPPSON_DIGITAL_FONT=/path/to/font.ttf. The optional resource is embedded at build time; the default preview uses a monospace fallback. Include applicable font license in future redistribution. No web runtime, no network during execution.

## Implementation
ParameterPort is a message-thread contract, not an audio-thread state container. PreviewPort is a bounded deterministic mock. Replace it with an adapter to engine/host parameters, with stable parameter IDs, unit mapping, nonblocking reads and host gesture begin/end. Do not duplicate the engine state or call GUI code from processBlock. The proposed retune range is 0–100 ms; reconcile against real engine semantics before integration. The note mask always keeps at least one selected note.

OpticalEditor.h is reusable independently of the preview window/application. ApvtsParameterPort.h provides an optional JUCE adapter with an explicit canonical ID map, range checks, atomic reads and host-notified writes/gestures. The adapter has not been built against a real processor; validate engine parameter semantics before adoption.

Native sliders, toggle buttons, ComboBox menus and tab navigation are wired to the same preview state. Knob text is fitted into a safe inscribed rectangle and clipped to glass; arc and dot derive from the slider's normalized value. Chassis is cached; no full-window repaint timer, blur shader, WebView, or per-frame SVG parsing. EditorViewModel owns the message-thread projection and gesture lifetime. Polling at 30 Hz coalesces dirty controls, not host automation; unchanged polls invoke no control updates. See ARCHITECTURE.md. This is a fixed-size first implementation, not yet a HiDPI/host-qualified pixel match.

## Qualification
Model and ViewModel tests run without JUCE. The scoped workflow compiles the preview plus native component smoke on Windows with the same pinned JUCE commit used by ArSonMix. This is not a production mixer build.

## Explicitly not implemented yet
Actual audio DSP, real-processor integration and testing of the APVTS adapter, real signal telemetry, full preset A/B/save/undo, XY editing, FX algorithm selection/reorder/remove, motion pattern browser, true tempo-synced playhead, complete visual parity and host lifecycle qualification. Do not label this as a release build. Future milestones must verify native build, screenshot parity, all controls, parameter persistence/automation and audio-host integration before admission to shipping builds.
