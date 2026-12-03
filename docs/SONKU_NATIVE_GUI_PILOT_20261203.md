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
