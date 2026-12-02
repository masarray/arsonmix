# 8D-SonKu native SVG/PNG pilot

The 898 x 535 user-approved SVG is retained under assets/fx/sonku-native/faceplate.svg.
The chassis uses the existing EQ31 brushed-metal JPEG with a dark overlay. The room,
speaker, thumb, and gold-cap PNGs are extracted from the supplied SVG, not newly
authored production art. The listener was baked into the room; the native stage
makes a provisional cyan foreground cutout once for depth occlusion.

## Activation

Build Windows with the normal canonical profile, with ARMIX_SONKU_NATIVE_GUI_PILOT=ON
(default for this branch). Launch from PowerShell:

```powershell
$env:ARSONMIX_SONKU_NATIVE_GUI='1'
& '<path-to-portable-executable>'
```

Open a live 8D-SonKu insert. Native open is admitted by exact channel / slot /
instance / epoch / revision; explicit rejection falls back to the original editor.
Offline, retained-offline, browser preview and ordinary launch remain on the
existing editor. There is one native SonKu window in this pilot. No change to
PCM, DSP, state bytes, preset persistence, or the existing ACK consumer.
The new UI submits through nativeSonKuSet and routingNativeFxInsertBypass.

## Qualification required before default enable

- Windows compile and live field test with the explicit environment flag;
  verify actual native HWND and no SonKu DOM animation.
- A/B closed/static/orbit, same device/buffer/DPI/scene, measure process CPU,
  WebView GPU, memory, native frame pacing and audio underruns.
- Verify preset values/selection, all capability-dependent controls, power,
  live gestures, drag, bypass, rack mutation, graph revision, device rebind,
  reopen, minimize and stale target recovery. Compare actual screenshot.
- Verify correct occlusion, gold-cap needle calibration, and source-asset quality
  at 100/150/200% DPI. Small/large mode, exact listener alpha, and native offline
  parity are not yet implemented; leave runtime opt-in until these are resolved.
- No merge/release or performance claims before test evidence.
