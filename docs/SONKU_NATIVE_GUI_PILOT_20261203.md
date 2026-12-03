# 8D-SonKu native SVG/PNG pilot

The 898 x 535 user-approved SVG is retained under assets/fx/sonku-native/faceplate.svg.
The chassis uses the existing EQ31 brushed-metal JPEG with a dark overlay. The room,
speaker, thumb, and gold-cap PNGs are extracted from the supplied SVG, not newly
authored production art. The listener was baked into the room; the native stage
makes a provisional cyan foreground cutout once for depth occlusion.

## Activation

The independent pilot branch builds with `ARMIX_SONKU_NATIVE_GUI_PILOT=ON` and defaults to native JUCE. Set `ARSONMIX_SONKU_NATIVE_GUI=0` before launch for the explicit same-EXE WebView comparison. The accepted live FX Rack identity dispatches directly to JUCE; native rejection has no automatic WebView fallback. Offline/retained editing remains unmigrated. Saved live legacy modes open without changing audio; unsupported controls are disabled, and current spatial sound is an explicit dropdown upgrade through the canonical SET/ACK path. Legacy runtime qualification remains required. This branch is draft and independent of canonical WebView release #1034.

Small/Large use the existing 898×535 faceplate and approved header artwork, with Large 100% and Small 80% nominal logical scale, reduced further only to fit the current display work area. The size toggle does not touch DSP or edit ACK state. Windows DPI/interaction verification is still required.

## Qualification required before delivery

- Windows compile and live field test with the default native route;
  verify actual native HWND and no SonKu DOM animation.
- A/B closed/static/orbit, same device/buffer/DPI/scene, measure process CPU,
  WebView GPU, memory, native frame pacing and audio underruns.
- Verify preset values/selection, all capability-dependent controls, power,
  live gestures, drag, bypass, rack mutation, graph revision, device rebind,
  reopen, minimize and stale target recovery. Compare actual screenshot.
- Verify correct occlusion, gold-cap needle calibration, and source-asset quality
  at 100/150/200% DPI. Small/Large controls are implemented but Windows DPI/resize unqualified; exact listener alpha and native offline parity remain open; live legacy compatibility is implemented but not runtime-qualified.
- No merge/release or performance claims before test evidence.

## Owner FIELD visual corrections
Original 898×535 reference and V2 atlas remain archival. Production uses a clean independent 192×192 RGBA gold cap with stationary lighting and a native rotating pointer; no crop of flattened artwork. Radial ticks are 5–7 logical px long, 2.2 px wide. Clean mechanical atlas retains all 20 cells and exact geometry, reduces brightness steps and removes scratch paths; stable text/LED coordinates. IEC power and X glyph use the native ImmerSIB built-in language. Native compact dropdown and popup colors. On local SET/ACK, capability availability no longer oscillates; writes still pass the existing busy/identity gates, no speculative DSP changes. Native slider values remain authoritative; presentation-only pixel interpolation smooths external readback changes. Stage geometry smoothing (45 ms time constant) and retained orbit phase during duplicate observed azimuth preserve continuous animation. The existing bounded 20% phase correction is unchanged. Neither time constant nor 1 s observation grace is a measured tuning result; validate with physical control sweeps, compare static/orbit, and inspect actual GUI at all supported DPI. No audio callback or DSP source change. Owner FIELD report confirmed smooth free-running orbit, but all revised controls require actual visual acceptance.

## Owner FIELD 162d15e8 rejected flat hardware and reported whole-Windows lag
Replace production knob/button skins with byte-identical original Guitar FX artist-source PNGs (machined brushed steel knob, gold rim, physical pointer and dark metallic recessed key bodies). Preserve original artwork; 3-slice key cache maintains corners across four logical dimensions. Static dial raster and contact shadow cached once; pointer rotates as part of the artist PNG. Pointer offset 30 degrees is an initial geometry estimate; lighting rotates with knob; inspect actual Windows presentation. Figma V2 mechanical-keys screenshot reviewed, geometry retained; no Figma mutation. Passive read reuses the host's existing canonical 12 Hz console snapshot for up to 200 ms, re-leases exact epoch/revision/channel/slot/token every time, retries fresh on stale lease. Open/SET/power use fresh reads. Flat scalar settings comparison avoids JSON serialization. Existing opt-in GUI performance output includes sonkuPassiveReuse and sonkuFullReads. Render room at nominal size when possible, skip redundant foreground blend when rear sprites do not overlap listener. No new DSP, thread, renderer, global buffering, GPU mode switch, timer or WebView modification. Source work reduction is not measured FPS/CPU improvement; verify runtime with collector and equivalent workload.

## Binding owner correction: reuse SonKu WebView, no redesign
Owner explicitly rejects Guitar FX substitution. Reference is read-only PR #1034 HEAD 5c0ab87b538dd0eb4abb90dbbf4d7b220b42af30, asset site/preview-v2/assets/sonku-v12-knob.png blob 7bae3ba396c9c952d7e549e7236bf4ece257d147 (96x96). Embed exact bytes; translate original CSS sepia/saturate/hue/brightness once, clip original image into the source proportions, preserve fixed lighting, original dial/body shadow, independent pointer. Exact 21 SVG segment coordinates and bipolar yaw logic copied from V12 JS; key raster translates actual skv12-key CSS colors/stops, angle, inset highlights, pressed depth, LED and shadow. No new visual design or Guitar FX assets in native render path. Native shadows/antialiasing are translations, not pixel-perfect browser rendering claims. Also correct three ambiguous juce::var assignments causing MSVC C2593 in FIELD 47053498454. Prior optimization retained. No DSP change. Actual native desktop visual comparison still required.
