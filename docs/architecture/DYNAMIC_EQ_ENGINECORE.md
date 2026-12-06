# Dynamic EQ — Aurora Titanium / isolated M1

Owner approved the design on 2026-12-06. [Final Figma master](https://www.figma.com/design/HtEE6Edep5cNWgLeH75et6?node-id=27-168); advanced 27:401, band active 31:188, bypass 31:421, static 31:654, expanded 31:887, static bypass 35:304. Seven editable 960x560 frames, inspector 560x120, graph 828x420 inside display, 23 prototype reactions. Do not redesign accepted surfaces, shared ArSonMix meter or existing FX. For the native editor reuse the canonical owned floating-window close control; do not introduce a bespoke X. Prototype is not a live audio editor.

## DSP decisions / contract
- Isolated C++20 module within engine/builtin_fx/dynamic_eq; no changes to mixer graph, catalog, session persistence or existing channel/graphic EQ. One host callback at eventual integration; no second audio device, VST dependency or WebView.
- 24 fixed slots, stereo minimum-phase TPT-SVF; Bell, Low/High Shelf, HP/LP (12 dB/oct), Notch. Dynamics on gain-bearing shapes. Requested frequency remains 10..24000 Hz; effective frequency capped at 0.45*fs; editor must show effective limit. Q 0.2..20, static gain and signed range each +/-18 dB, threshold -80..0 dBFS, attack .1..200 ms, release 5..2000 ms.
- Independent frequency-selective feed-forward detector with stereo-linked maximum of per-channel smoothed power. Bell bandpass normalized to unity at center; low/high shelf use corresponding detector. Explicit external sidechain; absent sidechain is silence and flagged, not a hidden input substitution.
- M1 dynamics law is a smooth bounded activation over 12 dB, beginning 3 dB below threshold; signed range multiplies smoothstep. Fixed 5 ms power detector and user attack/release gain ballistics. This is an original initial law, not a claim of Pro-Q equivalence. Auto threshold/program-dependent timing and psychoacoustic tuning are follow-up.
- No sample buffering/lookahead; declared added latency 0 samples, not zero frequency-dependent group delay. Filter and mix morphing, 5 ms band/global bypass ramp, independent dynamics bypass preserves canonical dynamics intent. Output wet state is readback, not an optimistic UI state.
- Prepared control edits prewarp frequency and compute time constants off RT. Fixed 16-sample control quantum persists across block boundaries; gain LUT avoids pow/tan/exp in callback; log10 only per active dynamic band per quantum. Positive g/k interpolation and double filter states. Sparse bitmask; settled global bypass skips filter processing; inactive slots do not run. No allocation, locks, waits, FFT, I/O, logging, unbounded queue drain or callback-dependent UI work. CPU budget must be measured before product admission.
- Session uses existing FxSpsc, one serialized control producer, bounded 32-command audio drain, pending intents coalesced per slot, 30 Hz accepted snapshots only when editor requests telemetry, bounded queue backpressure without blocking. Prepare only stopped; view selection/details are presentation state, never DSP ownership. Host adapter must validate instance identity/epoch and serialize commands. Revisions are per-session, not saved preset IDs.

## Native editor contract
One editor instance per open FX, shared static SVG/cache for chassis/knob bodies/grid/shadows. Live graph and output meter consume accepted audio snapshots; independent analyzer worker using bounded PCM tap with dropped visualization frames under pressure (never audio). Use exact filter-response function when implementing graph, no fake simulated curve. Keep band power, dynamics power, global bypass independent; Alt-click and quick power, context menu, add/delete, direct values and selection. Advanced details are contextual. No per-band GUI workers. Native runtime controls, FFT, analyzer, output gain, stereo placement, slope extensions, solo/delta, presets/undo, automation, full response/telemetry parity and platform qualification remain outside M1.

## Evidence and milestones
M0 design baseline marked final; M1 isolated source + portable fixture, no host registration yet.
Run: cmake -S engine/builtin_fx/dynamic_eq -B build-deq -DCMAKE_BUILD_TYPE=Release && cmake --build build-deq --config Release && ctest --test-dir build-deq -C Release --output-on-failure
Or: g++ -std=c++20 -O2 -Wall -Wextra -Werror -fno-fast-math tests/dynamic_eq_core_test.cpp -o /tmp/deq && /tmp/deq
M2: measure exact response across rates/frequency/Q, parameter-transition stress incl. sidechain source changes, silence/denormal, worst-case deadline/headroom, attack/release and real musical material; optimize only measured hotspots; complete readback/response contract. M3: native lightweight editor + isolated PCM audition. M4: integrated built-in FX registration, .smix lifecycle/presets, exact-host portable FIELD and physical listening. No public release authorization.

Research (public mathematical principles, no proprietary source):
- W3C Audio EQ Cookbook: https://www.w3.org/TR/audio-eq-cookbook/
- Andrew Simper, trapezoidal SVF technical papers: https://cytomic.com/technical-papers/
- Giannoulis, Massberg, Reiss, JAES 2012: https://aes.org/publications/elibrary/elibrary-page/?id=16354
- FabFilter workflow benchmark: https://www.fabfilter.com/help/pro-q/using/dynamic-eq and https://prod.fabfilter.com/help/pro-q/using/processingmode
