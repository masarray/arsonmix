# M9 integrated public release readiness (qualification only)

Candidate branch: qualification/m9-antivals-release. The current protected main and all originating PRs remain unchanged.

## Immutable inputs
- Main: cc1e1b3fda62e3e5e1ea16a955424381c01f300b
- Mixer reliability / canonical FIELD #1034: 6233c71194b239926e528b31eadf8fec3186a7a9
- Harmony V2 M3.5 #1050: 9dd80a1574a00ae474af992a158369e654af0f30
- AntiVals M8 #1052: c7c1c81b723ebdc5b466e5d9895a2813b96743a4
- SonKu native #1048: 02bddd32c54b61855d8bac2246adb780cc33a4c8
- AntiVals licensed source snapshot: 91fc3db70b5ba1d628a1979965f3864937f241d0 (same code/GUI as qualified b7aacb173cc86cdea12c67db41c26e16a89bf2d5; only LICENSE and README changed).
- AntiVals main license-only reconciliation: 504f38c6b9b31368a17a71993ad947d97872344f (not the build input; it does not contain the qualified development core).
- Full mixer SVG migration #1049 excluded (separate next-generation migration).

Reconciliation retains canonical field changes, Harmony M3.5 and the M8-qualified DSP/GUI bytes under the licensed snapshot. SonKu native pilot uses fresh rack navigation lease rather than obsolete safe boolean; MIDI and SonKu share one existing native status snapshot, and qualified runtime editor cleanup remains in order. Existing SonKu WebView A/B available with ARSONMIX_SONKU_NATIVE_GUI=0. Native SonKu remains explicitly opt-in. Latest native SonKu uses Inter label faces and its qualified warmed-resource fixture; the Inter OFL notice is preserved. No new DSP tuning.

## Automated gates
The M9 workflow executes exact-source direct native chain (including 8ms AntiVals + live Harmony 0 added latency), full Windows CTest with candidate features enabled, exact actual GUI portable packaging, SonKu native runtime (V12 and V2), and ordinary full Chromium regression. Upload evidence only; no combined binary publication. A CI pass is not a physical ASIO, resource plateau, listening, or distribution licence pass.

## Integrated RC gates (before scheduling an installer candidate)
- Use the existing exact-SHA GitHub FIELD lane for a quick portable mixer build; it is not an M9 candidate when the AntiVals candidate flag is OFF. Never substitute its ZIP for the integrated RC. Keep the existing full M9 workflow as the software evidence gate; a completed job without exact CTest and package verification does not qualify.
- WIRE after I/O remap: supported live parallel SEND detach must retire only that edge; compare healthy MAIN and EXTERNAL L/R and the selected programme tap without interruptions. A SOURCE ONLY transaction that removes a primary OUT must keep the previous graph and audio when rejected live. Verify the explicit stopped edit independently; no automatic stop or mute on a rejection.
- Session persistence: set MAIN and channel fader/pan in a disposable session; close normally, reopen, and verify accepted values and the actual PCM ratio. Repeat with an inserted VST3 whose state checkpoint is pending. Untested field reports or a controller value without stored readback are not PASS.
- Freeze the verified integrated SHA and real candidate feature flags before selecting the installer path. The standard owner FIELD/FAT flags alone do not enable the integrated M9 features. Qualification is not permission to tag, merge, change the updater, or distribute the combined candidate publicly.

## Owner release decisions (OPEN)
1. Confirm rights to remaining third-party materials and terms. AntiVals project-owned code and original GUI scope is documented at the licensed snapshot and reconciled to AntiVals main. Before any public combined binary, verify the notice, source archive/pins, approved dependencies/assets, and the package-to-source link.
2. Actual hardware acceptance on candidate build and same SHA: ASIO 48k/64/128/256 plus supported 44.1/96k, physical loopback, clean dry channel, routing save/restore, no dropouts/mutes/graph resets, 15-minute multi-instance stress and singer listening. Compare sonku native vs WebView using existing collector in warmed batches with no unrelated captures, report private bytes/handles/GDI/USER plateau rather than assuming no leak. Offline/retained SonKu still not migrated; record usability/release scope.
3. Review outstanding native MIDI (not exposed in AntiVals), the independent [professional corpus signal-safety report](https://github.com/masarray/antivals/actions/runs/47310594768) and actual singer listening. No public Beta/stable quality claim while open.
4. After explicit approvals, use existing protected exact-SHA owner release dispatcher, not direct gh publish. CMake tagged builds reject new candidate FX switches until reviewed admission. Do not change public updater, signing or tag flow for this qualification branch.

Owner-local recipe: docs/ANTIVALS_M8_OWNER_FIELD.md, use this branch and enable -DARMIX_NATIVE_HARMONY_V2_CANDIDATE=ON -DARMIX_SONKU_NATIVE_GUI_PILOT=ON with FIELD_PREVIEW=true, -DBUILD_TESTING=ON for full regression. Run ctest --test-dir build -C Release --output-on-failure before owner-local packaging. Evidence manifest currently deliberately retains FIELD_PREVIEW_FULL_CTEST_NOT_RUN label until verified exact CTest and physical gates are reconciled separately.
