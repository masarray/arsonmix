# M9 Windows Beta: release admission and installer proof

This is a review checkpoint, not an approval, public tag, or second publishing lane. Do not trigger a build from this document. The planned Beta is distinct from the published Windows Alpha .34 update bridge.

## Exact evidence and scope

- [M9 code qualification](https://github.com/masarray/arsonmix/actions/runs/47458666336) for d25ac4856387c819454c7d83ec05dd455aae9821 passed full Windows CTest (136/136), native AntiVals chain, SonKu runtime, Chromium, and owner FIELD package verification. The Windows job recorded package EXE SHA-256 `1afd79f9fefbd827b6d25828527486748cdee70a46016216952c9843c647da6b` and checked AntiVals at 91fc3db70b5ba1d628a1979965f3864937f241d0. This is not the final public package.
- Owner FIELD confirmed cold MON recovery, retained window size and tested session faders/routing/rack/per-FX state. Lack of field evidence for legacy XComp recall, ASIO/loopback continuity and multi-instance listening/dropouts remains explicit; do not import these as PASS.
- Intended public additions are built-in AntiVals, Harmony V2 and SonKu native SVG. Keep admitted ImmerSIB/SonKu audio profile and currently approved FactoryFX policy. The actual M9 FIELD enables other owner-audition FX through FIELD_PREVIEW; do not set it in the public lane or claim equivalent flags. The exact public build must independently verify native catalog identities and exclude unapproved FX. Preserve this distinction in the manifest and tests.
- Keep the existing owner #450 path, branch protection and attestation path `.github/workflows/alpha-preview-publish.yml` under `refs/heads/releases/alpha/<tag>`. Any Beta enablement must be reviewed end to end across the main controller, Windows configure, attested assets and isolated publisher, and leave prior Alpha behavior intact. Do not replace tagged CMake admission with an unrestricted boolean or treat a successful public Alpha as a Beta approval.

## Private qualification configuration

From a clean Windows x64 tree, use the usual pinned AntiVals/JUCE/WebView2 checkouts and atlas preparation. Provide a separate clean checkout of owner-tested d25ac4856387c819454c7d83ec05dd455aae9821 at `m9-field-gui-reference`. Both GUI bundles are assembled with the same Windows/Python runner so the gate does not mistake host-dependent assembly bytes for a different design. Only the private qualification build uses this CMake init file:

```powershell
Remove-Item Env:FIELD_PREVIEW -ErrorAction SilentlyContinue
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -C cmake/M9BetaQualificationCache.cmake "-DARMIX_M9_GUI_REFERENCE_SOURCE=$PWD/m9-field-gui-reference" "-DJUCE_ROOT=$PWD/third_party/JUCE" "-DJUCE_WEBVIEW2_PACKAGE_LOCATION=$PWD/.deps" "-DANTIVALS_ROOT=$PWD/av-source" "-DANTIVALS_UI_DIR=$PWD/av-ui" -DBUILD_TESTING=OFF
cmake --build build --config Release --target ARMixConsole --parallel 2
```

This creates a development-version build for private qualification, not a release or proof of completed Windows testing. The exact profile rejects tagged releases, FIELD environment, accidental candidate contamination, wrong architecture and missing intended FX. The production catalog compiled into this console must include the four named picker entries and exclude the three unadmitted private FX. The already-admitted SonKu P9.9/ImmerSIB acoustic definitions are retained; experiment cache overrides are rejected. Owner builds remain under the normal sealed FIELD/provenance policy. Before any public enablement, port the reviewed check into the same protected publication lane and qualify the exact approved tagged configuration; do not use this private switch to bypass admission.

## Corresponding-source inventory to verify and publish

Deliver the exact release commit and scripts, source and notices for all combined code and shipped assets, and verified download access for each component. A GitHub auto-generated ArSonMix archive alone omits externally checked-out sources. These are candidate pins, not an approved legal receipt:

- ArSonMix + in-tree Harmony V2, SonKu engine/editor, Inter fonts and HRTF materials: exact final release SHA; keep the Inter OFL, both original KEMAR Gardner/Martin attribution and the derivative MIT notice. See `docs/THIRD_PARTY_8D_SONKU_HRTF.md`.
- [Native AntiVals](https://github.com/masarray/antivals/tree/91fc3db70b5ba1d628a1979965f3864937f241d0): this exact AGPL-3.0-only licensed code/original artwork and resource build recipe, not AntiVals main.
- [JUCE](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53) 8.0.15: exact checkout. WebView2 SDK NuGet 1.0.3485.44 remains separately licensed; preserve publisher terms.
- Approved FactoryFX binaries must match their release artifact digests and VST3 identities. Check source availability, pins and notices against `config/factoryfx-approved-releases.json`; ArSonKuPik is not part of this inventory. Verify installer-specific dependencies/redistribution and notices from the actual staged package as well.

## Binding source inventory into the public release

Before generating the final Windows Beta Portable ZIP, use:

```powershell
python scripts/release_trust_manifest.py create-m9-source --directory dist --platform windows --tag v0.5.0-beta.1 --sha $env:GITHUB_SHA
```

Carry the identical `CORRESPONDING_SOURCE.json` into the final release assets and Portable root. The Beta-only trust manifest rejects a missing report, branch/floating or changed source pins, and a parent release notice not identical to what Portable actually contains. Existing Alpha assets and verifier behavior are unchanged. This is an exact artifact binding, not proof that all third-party rights, notices or installer source delivery have been approved.

## Windows update and rollback proof

The preparatory FAT fixture can select `-M9Beta` only for the exact first official Beta candidate, within the existing protected namespace on a disposable ArSonMix Windows runner. It must verify the candidate receipt/digest, verify the genuine Alpha .34 installer through hosted attestation with exact source and signer digests, install the baseline, upgrade the real installer, verify the installed application and unified updater, and roll back to the baseline while preserving a unique Studio .smix sentinel. It is an installer-and-policy test, not a live public-feed discovery or Portable activation test. The existing M9 workflow has a designated read-only qualification ref, `qualification/m9-beta-windows-rc`. Only that exact repository/ref runs `-M9Beta -QualificationOnly`: it builds the real ARMixConsole once, audits the exact GUI bytes embedded in the staged EXE, stages the exact three FactoryFX, builds the installer, and exercises the genuine .34 to candidate transition and rollback. The owner-approved RC uses native and installer version `0.5.0-beta.0`, exact full CTest on the same configured build and the existing owner CMS recipient. It uploads receipts and only encrypted Portable/Setup bytes. The ref has no permission to tag, publish or distribute a public artifact. The first public `v0.5.0-beta.1` still requires the final protected publication qualification. Retain the separate Portable continuity and rollback proof and validate real feed discovery once the already-qualified public release is visible. Never describe a manual baseline migration for legacy roots as automatic.
