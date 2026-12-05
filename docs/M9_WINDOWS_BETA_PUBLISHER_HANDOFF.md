# M9 Windows Beta: release admission and installer proof

This is a review checkpoint, not an approval, public tag, or second publishing lane. Do not trigger a build from this document. The planned Beta is distinct from the published Windows Alpha .34 update bridge.

## Exact evidence and scope

- [M9 code qualification](https://github.com/masarray/arsonmix/actions/runs/47458666336) for d25ac4856387c819454c7d83ec05dd455aae9821 passed full Windows CTest (136/136), native AntiVals chain, SonKu runtime, Chromium, and owner FIELD package verification. The Windows job recorded package EXE SHA-256 `1afd79f9fefbd827b6d25828527486748cdee70a46016216952c9843c647da6b` and checked AntiVals at 91fc3db70b5ba1d628a1979965f3864937f241d0. This is not the final public package.
- Owner FIELD confirmed cold MON recovery, retained window size and tested session faders/routing/rack/per-FX state. Lack of field evidence for legacy XComp recall, ASIO/loopback continuity and multi-instance listening/dropouts remains explicit; do not import these as PASS.
- Intended public additions are built-in AntiVals, Harmony V2 and SonKu native SVG. Keep admitted ImmerSIB/SonKu audio profile and currently approved FactoryFX policy. The actual M9 FIELD enables other owner-audition FX through FIELD_PREVIEW; do not set it in the public lane or claim equivalent flags. The exact public build must independently verify native catalog identities and exclude unapproved FX. Preserve this distinction in the manifest and tests.
- Keep the existing owner #450 path, branch protection and attestation path `.github/workflows/alpha-preview-publish.yml` under `refs/heads/releases/alpha/<tag>`. Any Beta enablement must be reviewed end to end across the main controller, Windows configure, attested assets and isolated publisher, and leave prior Alpha behavior intact. Do not replace tagged CMake admission with an unrestricted boolean or treat a successful public Alpha as a Beta approval.

## Corresponding-source inventory to verify and publish

Deliver the exact release commit and scripts, source and notices for all combined code and shipped assets, and verified download access for each component. A GitHub auto-generated ArSonMix archive alone omits externally checked-out sources. These are candidate pins, not an approved legal receipt:

- ArSonMix + in-tree Harmony V2, SonKu engine/editor, Inter fonts and HRTF materials: exact final release SHA; keep the Inter OFL, both original KEMAR Gardner/Martin attribution and the derivative MIT notice. See `docs/THIRD_PARTY_8D_SONKU_HRTF.md`.
- [Native AntiVals](https://github.com/masarray/antivals/tree/91fc3db70b5ba1d628a1979965f3864937f241d0): this exact AGPL-3.0-only licensed code/original artwork and resource build recipe, not AntiVals main.
- [JUCE](https://github.com/juce-framework/JUCE/tree/91ad83ae34a81e0833b1a2b0866f54846370ae53) 8.0.15: exact checkout. WebView2 SDK NuGet 1.0.3485.44 remains separately licensed; preserve publisher terms.
- Approved FactoryFX binaries must match their release artifact digests and VST3 identities. Check source availability, pins and notices against `config/factoryfx-approved-releases.json`; ArSonKuPik is not part of this inventory. Verify installer-specific dependencies/redistribution and notices from the actual staged package as well.

## Windows update and rollback proof

The preparatory FAT fixture can select `-M9Beta` only for the exact first official Beta candidate, within the existing protected namespace on a disposable ArSonMix Windows runner. It must verify the candidate receipt/digest, verify the genuine Alpha .34 installer through hosted attestation with exact source and signer digests, install the baseline, upgrade the real installer, verify the installed application and unified updater, and roll back to the baseline while preserving a unique Studio .smix sentinel. It is an installer-and-policy test, not a live public-feed discovery or Portable activation test. The workflow does not invoke the new mode yet. Retain the separate Portable continuity and rollback proof and validate real feed discovery once the already-qualified public release is visible. Never describe a manual baseline migration for legacy roots as automatic.
