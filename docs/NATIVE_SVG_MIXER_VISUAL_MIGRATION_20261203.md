# Native SVG/PNG mixer — visual migration M0
Baseline: 2385a6e4ff6f24c8fe5a444c5357f85502889ec0 (qualification PR #1034). Owner request 2026-12-03 authorizes evaluation of a native renderer preserving the approved assembled /preview/ appearance. No alternate public preview, no changes to canonical qualification, no engine/transport change, no release. This branch is an isolated design/reference milestone, NOT a functional replacement.

## Artifacts
- design-references/native-svg-mixer/original-hardware.svg: source-derived reference artwork, self-contained unchanged PNG payloads, not full-screen parity. Original CSS inline silver, rose and pan bytes are used instead of guessing similarly named PNG files. V9 key and PFL atlases are the assembler-selected source.
- assets.json: exact provenance. Figma import is for visual inspection only, not runtime code.
- scripts/capture_native_svg_mixer_reference.py: executable development capture of assembled /preview/ at actual CSS bounds, styles, pseudo-elements, sprites, and fold/view states. --all covers 3 sizes × 3 densities × 2 modes × 8 requested fold combinations; compare actual observed states (GAIN/FX interlock may make combinations unreachable), not synthetic states. Screenshots are reference only. No runtime/public output.

## Runtime design
JUCE native hybrid: one existing engine/session/ChannelId/EdgeId authority. Retain current ACK + accepted snapshot semantics; no new PCM graph, WebAudio, or parallel state authority. Replace the rendering adapter only after native parity. Parse basic SVG paths at initialization, load each original raster atlas once, use source rectangles for hardware states; do not rely on JUCE supporting every SVG feature. Cache bounded static panels by DPI/theme/size; keep text, meter, fader, wire and gestures independent. Use actual font, baseline and calibrated layout coordinates from the assembled oracle. No monolithic SVG parsing or whole-frame rerender. No new framework.

- Layout: shared section height solver for I/O, FX/GAIN, WIRE, PAN, fader, footer and pinned MAIN. Preserve bank/density, exact hitboxes, clipping and keyboard semantics. One layout per geometry change; interpolate shared rows when unfolding, not individual reflows. FX/GAIN interlock, preserve FX instance ownership and gain detent.
- WIRE: EdgeId-keyed cached paths, existing selected channel focus, no decorative MAIN cable, no phantom OFF/zero-level route deletion. Update geometry only on layout/selection/topology/scroll changes. Animate dash phase only where visible/active and invalidate affected bounds; no hidden animation work; do not infer audio flow from animation. Preserve all native routing intent/ACK.
- UI telemetry: bounded latest-wins meters at 30 Hz initial target, pointer drag at display cadence, final commit guaranteed. Control/ACK/scene operations are ordered and cannot be dropped. No allocations, locks, GUI, or driver work in audio callback. No synchronous engine calls from paint. RAII timers/subscriptions, bounded caches, visibility-aware pause and cancel, no second state owner.
- First native integration must be opt-in development only, never shipped as a second public GUI. A/B qualification uses the same session, hardware, sample rate, buffer, plugin load and controls. Measure total process-tree private bytes/working set, GPU memory separately, CPU, frame p95/p99, audio xruns and lifecycle slope (8h soak, 1000 folds and view changes, open/close FX). Provisional targets: >=60% reduction GUI incremental private bytes, p95 frame <=16.7 ms at 60Hz, no sustained leak slope after warmup, no new xruns. Do not conflate with total VST/engine RAM.
- Visual acceptance: screenshots 1366x768, 1680x900, 1920x1080 at 100/125/150/200% DPI; compare exact PNG interior and control bounds <=1 logical px after font calibration, perceptual diff for rendering backend antialiasing, owner review. All fold combinations, GAIN/FX, SOF, WIRE drag/remove/undo and animation, banks, MAIN alignment, gestures, popups, keyboard/MIDI/ACK. Preserve user-approved FX. Benchmark with and without WebView process tree; only retire renderer after native Windows build, functional regressions and hardware qualification.

References: Microsoft WebView2 performance https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/performance ; JUCE Drawable https://docs.juce.com/master/classjuce_1_1Drawable.html ; ImageCache https://docs.juce.com/master/classjuce_1_1ImageCache.html ; Component repaint https://docs.juce.com/master/classjuce_1_1Component.html ; Qt scene graph batching https://doc.qt.io/qt-6/qtquick-visualcanvas-scenegraph-renderer.html .

Status: source-derived artwork and capture utility only; full browser capture, Figma import, native implementation/build, performance and hardware tests NOT RUN. Figma file created https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW but MCP editing rate-limited. No fake visual parity.

## 2026-12-03 deployment reconciliation (M0 remains open)
Public build.json observed at the owner-approved URL: 1de91de6b9db104b0d37b5b1300dce47defd210e, branch fix/systemic-live-ops-gui-v210-20261129, APPROVED_SINGLE_GUI, runtimeBundleCssSHA256 f512f2dcc9d4973c, runtimeBundleBytes 985410, wire_source_sha256 14618eb62a59ad1fc6db54d0ef4f5ecbb9c7b0a8d1aafbc2bea5913b18815d24. Main cc1e1b3fda62e3e5e1ea16a955424381c01f300b differs; qualification 472835546bd0693d657bf314941bf995bef66296 is 360 commits ahead of published revision and one commit ahead of previous migration base (SonKu JS + its test only). Qualification includes newer approved features; do not revert them to public revision. All four original asset source blobs (six PNGs) identical across public, qualification and migration source; Figma originals remain valid for those assets only. Live browser tab text accessible; actual screenshots and public raw HTML comparison not yet obtained. Local DNS blocks direct GitHub/Pages checkout. Capture script now requires explicit commit provenance, empty output, file hashes, browser environment, observed fixture states and capture hashes; captures are not a completed Visual Reference Lock. Compact mode can reject FX/WIRE expansion; mismatched cases are not parity targets. Figma frames 1:2 and 2:2 are asset references, not full GUI. Product Design full workflow requires Work mode; no speculative clone. No native build or performance evidence. Keep PR draft.

First capture run 46979992808: published-source assembly and single-preview contract PASS, Fast UI contracts PASS, capture FAIL before first screenshot because the V29 operator composer deliberately hides #densitySelect and hard-locks Comfort. Corrected the capture fixture to honor the owner-approved operator UI (no forced hidden controls), assert rendered data-density, use actual active FX/GAIN selection and retain unavailable historical density modes as not applicable. Qualification checkout pinned to observed 472835546bd0693d657bf314941bf995bef66296 (PR metadata base SHA was stale). Added separate public-live capture with before/after deployment provenance and exact loaded resource byte checks against the assembled public source; no assertion of screenshot parity yet. Earlier incomplete artifact must never qualify. No production GUI changes.

## Popup silicone action keys — 5 Dec 2026
[Editable reference and press prototype](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=97-5030). Five states: neutral matte idle, unlit hover, internally lit momentary press with 1 px cap travel, steady LED for readback-selected controls, and inert disabled. The caption stays centred on the travel axis. No mottling, texture overlay or halo on adjacent buttons. Separation of momentary versus latched illumination follows the [dLive SoftKey LED model](https://support.allen-heath.com/hc/en-gb/articles/39821854915857-Surface-Setup); diffuse material is based on [Mekoprint's keypad guide](https://mekoprint.com/media/qy4gweiq/mekoprint_hmi_design-guide-for-silicone-rubber-keypads.pdf).

Native scope: existing Audio I/O, named presets, logical I/O, matrix toolbar, FX picker and channel identity. One opt-in look; a primary command is not an accepted toggle. No changes to crosspoint cells, catalogue inventory, shared close, main mixer, SoundPad, Player, audio engine, or routing command callbacks. The Figma Plugin Manager study is not a migration of scan/import functionality. Next UI work: compare the real Native Player with the current optical Figma reference, then close remaining Compatibility Tools and measure GUI CPU/RAM before any public cutover.

## WebView parity reset: candidate must pass real operator workflows

- Visual oracle: owner-approved assembled WebView from main `b3cbfb9`, not a Figma mockup or published sample project. Figma [mixer material](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=37-3831), [context tabs](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=58-4138) and [hardware cap controls](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=103-5235) are secondary asset/layout references. Compare the same saved mixer view, working area and DPI, with realistic device and one silent/no-audio profile separately. The 1000×704 capture from prior Windows FIELD showed flat per-channel color, different title/ribbon controls, and all racks labeled unavailable even in an editable logical document. Startup renderer proof is not an operator workflow pass.
- Closed in first source slice: restore the approved default strip color sequence without overriding saved identity, keep native and WebView release flags independent, and bind native no-PCM rack Add / Remove / slot bypass / rack bypass to the exact WebView durable logical document protocol. ACK alone does not paint committed state. Test stale workspace, occupied slot, mismatched catalog and output admission. Keep the public approved ImmerSIB sound in the SVG comparison build; private Natural Balance remains a separate audition.
- Still open, not optional for cutover: match mixer ribbon groups, bank selector, Gain/FX and density/zoom in each width; measured titlebar, ribbon and strip geometry with valid font renders (including 3 channels + MAIN); logical FX editor opening and real live/retained VST3 lifecycles; Player, SoundPad, Matrix, Scenes, project open/save, routing, keyboard focus/shortcuts, and accessibility. Existing native features need equivalent interactions, not only a matching screenshot. Test with the same session across both renderers before claiming parity; no default renderer change here.


### Owner reference: 06 · Full mixer — Black Glass · compact footer

Use [Figma frame 37:3831](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=37-3831) at 1920×1020 for visual review, with 54:4002 for the linked Black Glass header and 58:4138 for the contextual workflows. The assembled approved WebView remains behavior authority. Do not copy mockup values, simulated meters, or sample channel names into the running mixer.

This slice sets a 34/42px title/ribbon, shared 28px rail with ten real channel slots plus pinned MAIN, the approved Mixer command positions and nav SVGs, and a fixed 20px footer outside the strip scroll viewport. The visible filter is presentation-only; actual rack, channel and output actions keep their existing owners. The native renderer remains draft/FIELD; exact body and popup visual parity and complete workflow coverage are still open.


#### Windows FIELD audit against Frame 06 and public WebView

The first Windows Black Glass package is c59f953: verified native startup is not visual acceptance. Its compact field view shows wider fader/ruler spacing, generic CH badges, a read-only format badge, missing Phase, and missing direct-equivalent access to some Mixer commands compared with WebView. Figma intentionally hides some WebView quick commands in the default view; preserve real access through the proper workflow instead of cramming duplicates into the Mixer ribbon. Do not treat saved names, insert counts, or non-live reference meters as visual regressions. Compare the two renderers at the same working area and with the same saved session, device and fold state.

The strip ruler correction in fb1df12 was verified in the real [JUCE raster](https://github.com/masarray/arsonmix/actions/runs/47601989131/artifacts/15967667340). The next native M/ST key uses exactly the approved format-only control, with no optimistic face or change to the source/route payload. Phase remains unresolved: the WebView native interceptor does not expose a canonical polarity operation, so the demo control is not evidence of production support. Test remaining workflow actions, popup interaction, and matched-window screenshots before any primary renderer change.

#### Desktop authority and overlapping workflow tabs

The actual approved Windows desktop WebView remains the visual and interaction reference at narrow and wide sizes. Figma is a downstream design reference. For the titlebar, the owner explicitly chose the overlapping Figma tab silhouettes. The previous portable used six independent painted JUCE faces even after the nav arrow/disclosure SVG import. Import the two original 126×32 Figma faces for each of six tabs from the linked Mixer and five contextual variants. Use a 104 px advance at desktop size and a 22 px overlap, paint right-to-left below the captions, and preserve independent non-overlapping keyboard and pointer targets. Do not mistake the overlap correction for overall desktop parity.


#### Responsive desktop bank

Use the live desktop WebView at both user-provided widths, not a scaled 1920px mockup. The rail, titlebar, command row and fixed status footer remain fixed logical heights; the viewport reflows the accepted bank and MAIN. SoundPad reserves one original channel cell only when the bank can still fit at least three inputs plus MAIN. Below that it becomes a temporary overlay next to MAIN, without dropping an extra channel or opening another audio path. Bank width and slot count are applied together so opening the dock cannot perform two consecutive bank conversions. Keep actual device/zoom, workflow and saved session identical in the comparison; no audio configuration changes caused by resizing.

### Native Project menu

The [Figma Project menu and confirmation](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=209-5480) reuse the mixer metal, silicone actions and shared X. Live New Project, offline New, New from I/O defaults, Reset I/O and Open session archive call existing session dispatchers. Cancellation and stale accepted state never submit; the engine retains archive-before-swap and output authority. Scenes/Snapshot and Show workflows are separate; this does not remove Compatibility Tools or claim Windows field qualification.

### Native Studio Show Library

The [Figma Show Library](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=211-5579) uses the same brushed chassis, recessed readback and Close as other SVG tools. Browse remains available with output armed; mutating commands require fresh disarmed readback and verified inventory. Save, New Version, Recall and Recover use the existing native Show worker and correlated receipts even when no WebView exists. Recovery repairs disk only; it neither recalls nor arms. Snapshot Safe and local Scene Save/Recall are browser-preview simulation only. The desktop WebView hides them, so the native ribbon labels them preview-only rather than launching Compatibility Tools to a missing control. A future native Snapshot/Safe feature would need its own accepted graph and persistence contract; do not substitute a Show.

### Graphic EQ 31: native meter parity

The approved [GEQ31 Figma face](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW?node-id=146-3310) uses two six-step rows. Reuse the existing native editor's owner-authored SVG tracks, metal and knob; feed the stereo rows from the admitted ChannelId snapshot for the same epoch, graph revision and insert. A missing stereo side or offline editor stays dark; only explicit mono mirrors. Meter repaint is localized and requires a changed step on the GUI timer. No meter work, smoothing or signal alteration was added to PCM. Public WebView stays unchanged. Native S/M/L scales the existing face at 50/75/100% in the same owned window without reflowing the 31-band bank. When the desired size cannot fit, use the largest available mode at or below that preference and keep its controls reachable. Explicit user preference is stored separately from FX/session state. This is enabled only in the SVG mixer; matched Windows screen and interaction parity remains unverified.


### Matched mixer visual evidence (6 Dec owner captures)

The old `native-mixer-full-gain.png` was a 1666×880 strip-bank diagnostic: it excluded the application tabs/caption and showed an unrelated mock Host/Music session, disabled gain readback and an empty MAIN. The owner's FX/Gain reference images are 1920×1032 with the whole host. Compare only like-for-like: CI now captures both modes through `NativeMixerHostSurface` at 1920×1032, with the same fixture and WIRE expansion, ten strips plus MAIN, and no synthetic meter activity. These are JUCE renders with fixture state, not Windows hardware evidence.

Mixer surface changes: INPUT GAIN has the engraved G header and recessed body; MAIN retains its FX Rack when the other strips enter Gain; the expanded WIRE tray shows recognizable OUT/IN/LVL instead of two unlabeled rings. OUT/IN activity is read from accepted routes, collapsed sockets are quiet, and visible jack positions and hit/cable anchors use the same geometry. LVL here is a connection indicator, not a new drag control. No changes to PCM, session format, saved names or public WebView. Remaining visual/interaction differences must be confirmed using fresh Windows captures of the same saved session, DPI and view; these improvements are not a parity or cutover sign-off.

### Native-only development boundary and release gate · 6 Dec

The rejected Windows FIELD `d4fd793` opened native, but could not admit an existing
session containing `armix.builtin.bender.v1`. That shipping inventory did not
contain FLUX. Startup without a browser is not session/FX/routing parity.
Keep the approved public WebView artifact unchanged as the comparison oracle.

- **One native process, one engine, one state authority.** View renders editable
  Figma/approved artwork and handles input; the ViewModel distinguishes local
  gestures from pending commands and accepted readback. The existing C++ action
  owner admits the command and the engine provides ACK + snapshot. The native
  host already calls `dispatchNativeMixerIntent` directly; JS is not a transport
  for these commands. Keep ChannelId, EdgeId, revisions and the same readback.
- **Isolate browser transport in development without forking DSP.** The current
  native-primary target still compiles JUCE browser and packages approved HTML
  for explicit Compatibility Tools. Next qualify an opt-in native-only app
  build with no WebView2 requirement, browser process, browser payload or
  hidden compatibility fallback; only the separate WebView product build
  continues to carry that adapter. Browser-linked FX exceptions must fail
  qualification explicitly, not quietly instantiate a second GUI.
- **Do not accept fixture-only parity.** On the exact candidate, use a copy of
  a representative saved workspace with required FX, validate package catalog
  against that session, then exercise native Audio I/O including recovery and
  cancellation, pointer drag under interleaved readback, each actual IN/OUT/EXT/MON
  and WIRE operation, global/rack FX and real open/reopen. Compare native and
  approved WebView with the same session, compact/wide viewport, DPI and states;
  no cutover until physical Windows/device acceptance. Preserve missing FX data
  losslessly; never fabricate a catalog identity or auto-arm hardware.
- FX threads stay on canonical main or their chosen approved WebView release
  baseline. Native-mixer work lands only on the dedicated migration draft until
  reconciliation and real acceptance. No shared DSP/parameter/preset changes
  merely to align graphics.
