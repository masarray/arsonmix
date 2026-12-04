# M9 integrated public release readiness (qualification only)

Candidate branch: qualification/m9-antivals-release. The current protected main and all originating PRs remain unchanged.

## Immutable inputs
- Main: cc1e1b3fda62e3e5e1ea16a955424381c01f300b
- Mixer reliability / canonical FIELD #1034: 6233c71194b239926e528b31eadf8fec3186a7a9
- Harmony V2 M3.5 #1050: 9dd80a1574a00ae474af992a158369e654af0f30
- AntiVals M8 #1052: c7c1c81b723ebdc5b466e5d9895a2813b96743a4
- SonKu native #1048: ce910405eb44367abc0d35cdc19fb881acc306dc
- AntiVals canonical source: b7aacb173cc86cdea12c67db41c26e16a89bf2d5
- Full mixer SVG migration #1049 excluded (separate next-generation migration).

Reconciliation retains canonical field changes, Harmony M3.5 and existing M8 canonical DSP/GUI pin. SonKu native pilot uses fresh rack navigation lease rather than obsolete safe boolean; MIDI and SonKu share one existing native status snapshot, and qualified runtime editor cleanup remains in order. Existing SonKu WebView A/B available with ARSONMIX_SONKU_NATIVE_GUI=0. Native SonKu remains explicitly opt-in. Doto OFL text is added to embedded legal notice. No new DSP tuning.

## Automated gates
The M9 workflow executes exact-source direct native chain (including 8ms AntiVals + live Harmony 0 added latency), full Windows CTest with candidate features enabled, exact actual GUI portable packaging, SonKu native runtime (V12 and V2), and ordinary full Chromium regression. Upload evidence only; no combined binary publication. A CI pass is not a physical ASIO, resource plateau, listening, or distribution licence pass.

## Owner release decisions (OPEN)
1. Confirm rights to all AntiVals source, GUI art and other assets. Recommended compatible licence for ArSonMix's AGPL-3.0-only combined build: explicit AGPL-3.0-only AntiVals source/asset grant or legally reviewed compatible grant. No grant is made by this document. Record scope, copyright holders, license notice and exact commit in AntiVals before enabling public combined distribution. Supply corresponding source (including pinned dependency, generated atlas inputs and scripts) under applicable terms. Existing ArSonMix/JUCE/ASIO/VST3 third-party notices remain required.
2. Actual hardware acceptance on candidate build and same SHA: ASIO 48k/64/128/256 plus supported 44.1/96k, physical loopback, clean dry channel, routing save/restore, no dropouts/mutes/graph resets, 15-minute multi-instance stress and singer listening. Compare sonku native vs WebView using existing collector in warmed batches with no unrelated captures, report private bytes/handles/GDI/USER plateau rather than assuming no leak. Offline/retained SonKu still not migrated; record usability/release scope.
3. Review outstanding native MIDI (not exposed in AntiVals), M7 independent professional corpus and actual singer listening. No public Beta/stable quality claim while open.
4. After explicit approvals, use existing protected exact-SHA owner release dispatcher, not direct gh publish. CMake tagged builds reject new candidate FX switches until reviewed admission. Do not change public updater, signing or tag flow for this qualification branch.

Owner-local recipe: docs/ANTIVALS_M8_OWNER_FIELD.md, use this branch and enable -DARMIX_NATIVE_HARMONY_V2_CANDIDATE=ON -DARMIX_SONKU_NATIVE_GUI_PILOT=ON with FIELD_PREVIEW=true, -DBUILD_TESTING=ON for full regression. Run ctest --test-dir build -C Release --output-on-failure before owner-local packaging. Evidence manifest currently deliberately retains FIELD_PREVIEW_FULL_CTEST_NOT_RUN label until verified exact CTest and physical gates are reconciled separately.
