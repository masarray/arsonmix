# ArSonLink R4 native remote controls

Developer-only and default OFF. One private invitation, TLS 1.3 exact
certificate pin, one owner grant and immediate Stop are unchanged.
No new audio callback blocking or network work.

- Built-in FX parameters use actual NativeMidiScalarOwner descriptors, bounded
  DSP mailbox and settled receipts. Unsupported external VST3/custom editor
  parameter controls are not advertised.
- Channel administration uses actual native actions/gate for creation,
  retirement, rename, input gain, polarity and processing format where
  admitted; MAIN/MON deletion remains protected. New IDs are added to scope
  only after the exact canonical creation receipt and readback.
- Audio I/O is independent of the live roster once consented. The helper
  selects host-issued backend/capture/playback tokens. Existing application
  device request factory and native apply owner retain hardware lifecycle and
  actual receipt. Changed endpoint format negotiates AUTO. Results distinguish
  bound/unmuted, muted, restoration, remap, and unknown outcome. Pin masks,
  arbitrary rate/buffer changes and vendor dialogs are not supported.
  Local selection supersedes queued remote selection, and no network work is
  on audio callback. During an existing driver apply, IORESULT has a bounded
  longer timeout.
- Authenticated helper actions remain available while mixer is read-only;
  offline meter LEDs clear without losing confirmed controls.

Qualification: scoped TLS tests, simulated native gateway receipt/readback and
native UI raster checks are not a Windows physical test. No public or field
readiness claim, no native Internet relay deployment or browser Web Remote QR
client. Two-device hardware acceptance, full external plug-in parameters and
native Internet transport remain pending.
