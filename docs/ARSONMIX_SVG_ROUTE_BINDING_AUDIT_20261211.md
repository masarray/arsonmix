# Routing Matrix: WebView Beta.6 to SVG binding audit

Reference: WebView Beta.6, `b12142f5a624602f5425817a5aa738a211a340bc`. This compares source paths, not Windows hardware acceptance.

| Operator action | WebView | SVG and ownership |
|---|---|---|
| Internal primary or send | `web/approved-native-bridge.js`: submits `APPLY_WIRE_TRANSACTION` against accepted ChannelId graph. | `NativeMixerBank::crosspoint` submits existing `WIRE_ROUTE_ONLY`, `WIRE_CONNECT`, `WIRE_REMOVE`, or explicit `WIRE_CLEAR_PRIMARY` through the same native transaction owner. No route on hover. |
| Input patch | `matrixCrosspointChoice` picks a compatible mono/stereo choice; `applyMatrixRow` dispatches via the native source queue. | Existing `PhysicalPatchIntent` goes to `routingNativeSourcePatch` and `LiveAudioEngine::patchNativeInputSource`. A unique physical choice or explicit clear can apply from the crosspoint; overlapping stereo pairs and internal/app source changes use the existing picker. |
| MAIN and headphone remap | `applyMatrixRow` requires explicit selection, current pair readback and confirmation, then calls `routingPhysicalBusOutput`. | Same native bus output owner via `PhysicalBusIntent`; never an internal WIRE edit. Per-channel EXT remains an external output patch. |
| Visible state | ACK plus independently observed routing/callback readback; retain installed state until it is observed. | Same accepted source/graph snapshots and current epoch, workspace, graph revision and roster guards; color/hover are only presentation. |

Windows acceptance: try mono input, two overlapping stereo candidates, a stale device change, primary reroute, parallel send, and independent MAIN/MON remap. Confirm no changes on hover, no accidental reassignment of the other output, and compare accepted labels and real audio (not just UI state).
