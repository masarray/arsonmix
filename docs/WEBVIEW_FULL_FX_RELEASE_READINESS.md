# Next Windows WebView public beta: admission and handoff

This is source preparation, not a tag, release, or installer receipt. Preserve
the published v0.5.0-beta.1 and the approved assembled /preview/ visual source.
WebView is the desktop mixer; the 8D SonKu FX editor may be native JUCE SVG.
The native-primary mixer and private ImmerSIB Natural Balance audition do not
enter this candidate. Use the accepted ImmerSIB production sound and current
Main Reverb-Sis.

Integrate verified work against live Main, not a broad merge of the native
mixer draft. Verify the Windows Setup source contains the opt-in VB-CABLE
Finish action (#1104), and retain graceful upgrades and silent driver opt-out.
Group distinct bypass targets without changing PANIC, SoundPad, mute/solo
or parameter priority. Test shared hotkey Save, session reopen and two presses
from mixed bypass state in the assembled actual WebView. Test independent live
input change/Unassign, plug-in editor drag, and user session preservation.

## Exact qualification before a tag

1. Use the explicit `cmake/WebViewFullFxQualificationCache.cmake` initial
   cache, pinned dependencies and AntiVals original licensed source/UI assets.
   Do not repurpose the M9 Beta.1 cache or set FIELD_PREVIEW to stand in for
   production admission. Select a reviewed new prerelease identity once the
   trusted next-tag prepare/promote lane accepts it.
2. Build Windows once for the selected/protected source. Build the approved
   assembled current WebView, run full Windows CTest, actual WebView startup
   and broker handshake, and the scoped Chromium interactions for the same SHA.
   `verify_windows_spatial_fx_packaging.py --build-dir build --exe <packaged EXE>
   --require-rappson --webview-full-fx-receipt <receipt>` checks 21 compiled
   native FX catalog entries, pins the actual EXE hash and rejects the SVG
   primary or private tuning profile. Its receipt does **not** prove startup.
3. Verify the Setup contains that exact EXE, the signed pinned driver bundle,
   and corresponding source, notices and license inventory. Check fresh
   install, real last-public upgrade/rollback and setup hash. Give the owner
   the frozen prepared Windows candidate for attended ASIO/MON, FX and
   WebView checks before exposing bytes to the public updater. Obtain
   separate physical evidence rather than treating CI as owner testing.
4. Promote only the verified exact installer/portable payload using the
   trusted publication flow. Verify attestation, post-upload digests, updater
   and both landing pages. Do not alter Beta.1, dispatch the old alpha job or
   label an existing native FIELD ZIP as a public WebView release.

The existing public publisher admits historical Beta.1 and approved alpha
tags, not the next full-FX beta. This profile alone does not grant release
authorization in that publisher. Review the new tag/byte-promotion path
against the repo's immutable and signed release safeguards before any tag.
