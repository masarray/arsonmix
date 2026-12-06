# Dynamic EQ — native editor M3

Approved baseline: [Aurora Titanium FINAL](https://www.figma.com/design/HtEE6Edep5cNWgLeH75et6?node-id=27-168), advanced state 27:401. Artwork manifest identifies 34 original exported SVG layers. Source assets are local; no Figma URL, WebView, or JUCE standard knob in the rendering path. Static artwork is parsed and raster cached once at 2x, graph and meter draw from accepted DSP snapshots and actual pre/post PCM. Figma SVG filters may render differently in JUCE; native screenshot comparison remains necessary before visual acceptance.

## Ownership
- Core owns canonical band presence (including bypassed but editable bands), parameters, filter state and monitor (EQ amount, output trim, Delta, solo). Output trim and amount transitions are 5ms, global bypass remains dry. Delta is scaled EQ correction; Solo auditions a frequency-selective stereo bandpass, not the whole cascade. No delay or extra audio device.
- EditorModel separates pending gesture revision from accepted readback. Add/delete, graph drag, independent band/dynamics bypass, numerical entry, Q, shape, threshold, range, attack/release, external detector, one-shot Auto, undo/redo, A/B and local presets. Auto calibrates from measured detector power, not a continuously adapting auto threshold. A/B/undo history and local preset label are editor-local (host persistence later). MIDI Learn and fullscreen are host callbacks; Stereo and Minimum Phase are current engine status.
- AnalyzerTap captures bounded contiguous 2048-sample stereo pre/post windows via SPSC; drop visualization frames when full. Generation fence on reopen; no FFT, allocation or waits on callback. SpectrumComputer executes on control/UI timer, two packed stereo FFTs, no cancellation of anti-phase stereo. Editor uses 30Hz readback, cached paths and no analyzer when hidden. Meter peak is the captured-window peak, not full-stream peak hold; production meter admission remains M4.
- Native renderer is a Component mounted by host-owned window in M4. Native keyboard/numeric/menu surfaces are available. Graph uses measured response, no simulated data. Dynamic range marker drag and nominal static curve share canonical parameter and coefficient laws. Full dynamic envelope styling and native interaction evidence still need qualification. Fixed 12 dB view matches approved grid. Host MIDI, preset persistence and actual Windows appearance are not claimed.

## Verification
Portable core and binding qualification: existing Fast native contracts step. Optional exact-source JUCE compile/offscreen render target using an existing checkout: 

```sh
cmake -S engine/builtin_fx/dynamic_eq -B build/deq -DJUCE_ROOT=/path/to/JUCE
cmake --build build/deq --config Release
ctest --test-dir build/deq -C Release --output-on-failure
```

No device open in smoke. Native compile, screenshots, DPI/gesture proof and listening are separate from portable model regression. M4 integrates host registration/owned window, session/preset/MIDI, native PCM route and one FIELD portable build. Keep all accepted FX untouched.
