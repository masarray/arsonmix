# Integrated SVG cutover: one Windows candidate (7 Dec 2026)

Routine work in draft PR #1049 no longer starts the native renderer build or Windows packaging in the SVG workflow. Preserve the fast source checks; use targeted local component, pointer, render and command tests during implementation. The final integrated commit alone uses the subject suffix `[native-svg-cutover]`; the old `[native-mixer-field]` marker no longer requests packaging. Reconcile current main and draft HEAD, close the scope below, then freeze the commit and package its existing Windows target once. Do not ship a series of partial Portable builds. Never change the public WebView build for this work.

## Reference, asset and interaction contract

- **Freeze one reference per surface.** Record the approved Figma frame/revision, the assembled WebView commit, and the paired session fixture. If Figma and WebView disagree visually, reconcile the reference rather than silently drawing a third design. Figma owns approved appearance; WebView and the existing engine contract define behavior, including recovery and rejection.
- **Export parts, not a screenshot.** Reuse named assets and visual states. Record bounds and logical hit areas separately, including optical offsets; a shadow may extend outside a control but never enlarges its hitbox or shifts layout. Check the export in the pinned JUCE renderer: parsing is not proof filters, masks, compositing, or text render faithfully. Use verified SVG for vectors; if a static material layer cannot be reproduced, use the exact approved pre-rendered transparent asset at the required scales. Keep controls, live labels, meters, selection, and layout native. No runtime browser or remote asset required.
- **One engine owner and a testable UI adapter.** Route native gestures through the existing validated commands and accepted readbacks. Keep immutable or bounded state handoffs; no device/file I/O, GUI calls, or locks that can wait in the audio callback. Coalesce meter and input repaint on the UI side. Keep rejection display local and leave healthy audio/routing untouched.
- **Compare the same state, then exercise it.** Capture the assembled WebView and actual JUCE with matching input fixture, width, scale, font, theme, selected tab, and settled state; make meter values deterministic. Use region comparisons for geometry, art and typography, not a blanket RGB threshold across different renderers. Check pointer and keyboard input, one-command/ACK/readback, reopening, and invalidation separately. An offscreen image proves local drawing, not Windows compositing/focus or physical ASIO continuity.

Primary references: [Figma export settings](https://help.figma.com/hc/en-us/articles/13402894554519-Export-formats-and-settings-for-static-designs), [JUCE Drawable SVG support](https://docs.juce.com/master/classjuce_1_1Drawable.html), [Playwright visual comparisons](https://playwright.dev/docs/test-snapshots), [JUCE AsyncUpdater real-time limitation](https://docs.juce.com/master/classjuce_1_1AsyncUpdater.html).

## Existing Figma designs: reuse before creating anything

Source of truth: [ArSonMix Figma master](https://www.figma.com/design/fI4OYD8s0Tj91TmIZKQpcW). Resolve the owner-selected revision before porting. If approved artwork exists, use that frame and its original exports, then wire its actual hit areas to the existing engine. Do not add a new design frame, redraw the faceplate in code, or turn an older reference screenshot into artwork just because its native editor is missing. If a frame is only an interaction reference or several revisions exist, establish which one was accepted; absence on this page does not prove there is no separate approved file.

| Surface | Existing design to reuse / check first |
| --- | --- |
| Main mixer + compact variants | Figma 37:3831 and approved responsive variants; reuse V51 optical meter assets and shared Close 206:5526. |
| Audio I/O + named presets | Figma 16:2152, 19:2152 with 71:4649 interaction reference. Use actual verified device capabilities, not demo dropdown data. |
| WIRE / routing | Figma 21:2492 and 72:4587; 71:4615 interaction flow. |
| Plugin Manager | Figma 72:4526, filter states 125:1269; 71:4598 interaction flow. |
| ArSon Player | Figma Prism Glass 193:5255, compact 201:5423; keep actual transport/queue readback. Do not revert to older Player frames. |
| SoundPad and channel identity | Figma 80:4682, 71:4717 interaction reference; use the already approved shared meter/fader/nameplate. |
| PEQ, Compressor, GEQ31 | Figma 138:3155 (Titanium Studio) and 130:3979, 130:4159, 130:4324, 146:3310 (GEQ31 bypass). Reuse the checked-in titanium/GEQ assets; do not create replacement skins. |
| Auto Ducker, de-Ezzer | Figma 148:5143, 148:5558. Their existing native bindings are not proof that the installed artwork matches; compare them to these frames before any visual changes. |
| Legacy Harmonice | Owner-selected Figma KeyDeck 173:5915; original grain, cap and vector layers in assets/fx/harmonice-keydeck. Use the same retained v1 processor. Do **not** ship the old wheel appearance or substitute Harmony V2. |
| Specialist FX files | Keep the already integrated approved artwork for Dynamic EQ, OPTIC, Guitar Forge and SonKu; use their own Figma/provenance references in docs/architecture/DYNAMIC_EQ_ENGINECORE.md, docs/OPTIC_CREATIVE_VOICE_CANDIDATE.md, design-references/guitar-fx, and assets/fx/sonku-native. Do not overwrite their parallel work. |
| FX without a resolved master entry | Check owner-selected files and checked-in asset provenance before changing art. Existing editor support is not permission to create a second design for Anti Noiz, Enhancer, Limiter, KeyControl or another FX. |

## Fast visual loop: compare the same named region, not a whole-screen score

1. Capture the exact assembled WebView with `scripts/capture_native_svg_mixer_reference.py`; keep its revision and geometry JSON. For the paired run use one deterministic session (identities, inserts, routing and levels), view, fold state, window size and device scale. Capture desktop and the three-strip bank first. The default WebView gallery and the synthetic JUCE gallery use different content; do **not** compare them for acceptance without a shared fixture.
2. Use measured DOM rectangles and computed styling for layout/typography evidence. Correct the matching approved Figma frame first, with shared variants for states; export **parts** and cache the pre-rendered static brushed metal/shadow only when the JUCE parser cannot reproduce a verified SVG effect. Never export the screenshot as the interactive mixer.
3. Render the native JUCE components locally using the hardware probe. Compare equivalent PNG crops at the same canvas origin/size/scale. `scripts/compare_native_svg_parity.py` (Pillow) produces WebView/Figma and WebView/JUCE side-by-side boards plus a region-ranked report. Begin with titlebar/ribbon, FX rack, WIRE/PAN, meter/fader and footer. Use a JSON map `{"ribbon":[left,top,right,bottom]}` in physical pixels. Do not resize or align away real offsets; exclude only explicitly documented transient telemetry. Review the largest regions, not a global score.
4. Treat the report as visual triage. Repeat narrow regression tests after editing. Exercise pointer/keyboard, engine ACK and accepted readback separately. Build Windows once after integrated acceptance for platform/HWND/ASIO checks, not for each change.

Example: `python scripts/compare_native_svg_parity.py --webview web.png --native juce.png --figma frame.png --webview-ref <sha> --native-ref <sha> --figma-ref <file-node-revision> --fixture '3+MAIN, 100%, FX Rack, demo-01' --regions regions.json --out /tmp/arson-parity`. Omit both Figma options when only the two rendered apps are being triaged.

| Scope | Evidence required before requesting the integrated candidate |
| --- | --- |
| Mixer, ribbon, compact layout | Render the same session at compact 3+MAIN and full-width, compare approved Figma 37:3831 and the matching assembled WebView state; compare bounds, depth, sprites, text and focus. No prototype screenshot as runtime artwork. |
| Mixer surfaces and control | Verify PAN, fader and gain reset/detents, selected strip, responsive layout, WIRE snap/abort/ACK, IN/OUT/EXT/MON, FX reorder/power, accepted readback, UTF-8. Use actual native pointer/render fixtures, not source-string presence alone. |
| Pop-ups and routing | Exercise Audio I/O, Plugin Manager, quick picker, Matrix, Scenes/Show, SoundPad, MIDI/Performance, identity and save/open; use one existing control/engine owner. Validate already-open/close/reopen and no fallback to browser. |
| Player | Compare Figma 193:5255 with actual responsive renderer, audio transport/deck controls, queue and persisted state. Local ARGB alpha is not proof of Windows window compositing. |
| Shipped FX inventory and old sessions | Verify each eligible product-catalog ID from actual build profile has an admitted, usable editor path where WebView did, including Rack open/close, bypass, controls, preset and reopen. Built-in processor or registry presence is not editor parity. See the exact-source inventory below; neither a browser fallback nor an unstyled generic editor qualifies. Preserve unknown/missing plug-in state rather than stripping it from a session. Reconcile independently merged effects by catalog ID and profile, not by feature-branch names or a fixed count. |
| Windows package and physical test | After integrated source/local acceptance, verify actual app and ZIP SHA, startup without WebView, FX/editor inventory and Windows render/interaction evidence from that candidate. Hardware, session recall and physical audio continuity remain separate acceptance evidence. Do not publish or replace Beta.2 on source or CI evidence alone. |

### Browser-free editor blockers (source audit, 7 Dec 2026)

These catalog entries originally depended on the WebView editor
(draft `103bbec` and main `6a29ebc`). Loading the DSP is not proof of a
working rack editor. The browser-free draft adds live Enhancer, Limiter,
KeyControl and Anti Noiz presenters. Exact visual, retained workspace and Windows cases
still need separate verification.

| Catalog ID | Scope |
| --- | --- |
| `armix.builtin.anti-noiz.v1` | Browser-free live presenter preserves the processor, preset data, observed GR/spectrum, three professional pages and soundcheck command admission. User preset save/recall share durable storage. Preset management/import/export, detached offline, exact visual parity and Windows presentation still need qualification. |
| `armix.builtin.arson-harmony.v1` | Live KeyDeck presenter uses the original v1 DSP, exact Guide ChannelId, existing presets and owned popup. Validate detached editing/old sessions and Windows presentation; do not substitute Harmony V2. |
| `armix.builtin.limiter.v1` | Native live presenter uses the existing CONTROL mailbox, sample peak ceiling, advisory delivery targets, analysis slot and accepted preset store. Legacy retained/offline use and Windows presentation are not yet qualified. |
| `armix.builtin.enhancer.v1` | Live rack presenter implemented under the browser-free profile; test uses the unchanged processor, factory presets, native command receipts and bypass art. Retained/offline and Windows presentation are not qualified. |
| `armix.builtin.key-control.v1` | Native V6.1 live presenter is enabled under the browser-free profile and uses the existing semitone PCM mailbox and retained insert lease. The material is from approved V6.1; real Windows presentation, exact motion and offline edits are not yet qualified. |

Auto Ducker and de-Ezzer now have native live rack presenters on the draft;
the earlier missing-editor list does not apply to those live paths. Retained
offline access and Windows ownership/bypass/readback still need verification.
Keep the existing profile and saved state; do not hide products or delete
old insert references to make editor inventory pass.

A verified build can be reused for distribution only when the exact approved binary, flags and provenance are unchanged. A failing check must be diagnosed; a green compile never substitutes for visual and functional parity.


### Detached built-in editors

The logical rack uses the existing approved faceplates for legacy Harmonice KeyDeck, KeyControl, Anti Noiz, Enhancer and Limiter. While no device is admitted, those faces bind to prepared, unpublished processors through NativeDetachedBuiltInFx: editing drains only the detached settings mailbox and does not run an audio callback. An unchanged popup does not rewrite the session. Changed settings are saved through the existing exact insert/workspace fence and durable .smix transaction on close. Offline power uses the same slot metadata command as the rack, while live-only features such as noise learning, audition and audio analysis are unavailable. Harmonice retains exact source ChannelIds in the session, not in portable presets. Run NativeDetachedBuiltInFxSmix together with NativeMixerOfflineFxDocumentTransactions; Windows window/device behaviour still requires exact FIELD evidence.
