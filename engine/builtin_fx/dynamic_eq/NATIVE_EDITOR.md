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

## WebView beta.2 integration (2026-12-07)
Baseline: exact release tag v0.5.0-beta.2 (b3cbfb933b8225bc44f6a6e46942835381ac6d20). Preserve approved mixer WebView files and all other FX. Enable private candidate with ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE=ON; public release and native-mixer migration flags excluded. Stable registry identity armix.builtin.dynamic-eq.v1. DEQ1 state stores validated band parameters, bypass, output and EQ amount; audition solo/delta not recalled. Audio ACK count proves serialized state settled; editor close drains pending through a temporary control timer. Native smoke target checks actual PCM, state, artwork decode and render; not proof of host pixel parity. Host sidechain, MIDI and fullscreen require separate binding. No released binary modified.

## M4 FIELD editor hardening
Private FIELD now enables Dynamic EQ by default and refuses an accidental OFF; ordinary/public builds remain separate. Meter peak reads all PCM samples independent of FFT window, retains overload maxima with bounded queue, has independent UI peak hold and exact V51 ramp. Spectrum OFF stops new FFT capture while leaving meter enabled. Dynamic envelope uses the same nominal coefficient law as DSP; dashed static geometry is cached. Raster copies of baked static artwork are released after composing base; no runtime RAM measurement claimed. Editor edit admission uses prepared session rate, not delayed PCM telemetry, and desired state has only one control owner. No Figma master edits. Native compilation/visual proof and actual Windows FIELD artifact remain separate gates.

## M4 lifecycle/interaction qualification
Closing the editor releases temporary Solo/Delta through the normal bounded control queue; persistent EQ state is not reset. Point geometry uses the prepared device rate before telemetry arrives. Popup completions are selection-scoped; drag history avoids a per-event copy of the previous band program. The native fixture uses the real production pointer dispatch and the host's active-editor deleter (BAND/DYN, Details, knob drag, undo, Solo/Delta close, three reopen cycles), and the root candidate CMake exposes `DynamicEqNativeEditorInteractionStateAndPCM`. This is source coverage, not a passed Windows run until actual evidence exists. No approved mixer assets or Figma master changed.

## Private beta.2 WebView FIELD lane (owner requested)
The existing successful WebView qualification-branch pattern is scoped to `qualification/dynamic-eq-webview-field`; explicit owner push marker `[dynamic-eq-webview-field]`, pinned release ancestry and exact path allowlist, read-only credentials and immutable checkout. The shared main dispatcher/protection, public beta tags and GUI publication remain unchanged. The lane uses the approved full-FX WebView cache plus DEQ, one targeted native JUCE fixture before the application build, native state/interaction screenshots, existing PE/manifest verification, 22 native descriptor entries (including recall-only entries), actual no-audio startup probe, and one portable artifact. Visual evidence is separate. `BUILD_TESTING=OFF` excludes unrelated CTests; explicit `ARMIX_DYNAMIC_EQ_FIELD_TEST` admits only DEQ. Neither native screenshots nor startup smoke are physical ASIO FAT or production admission.
