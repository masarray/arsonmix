# WebView Browser Windows release handoff

The production WebView source is merged at `5691b89dfdcf795cc626e07f7352b7a4493d174c`. Its Git tree matches FIELD `6d77390375a2ce0dc1936a3b8feab3243ec0767e`: Browser V8.1, From Application, adaptive mixer zoom, context-aware Audio Setup and AURORA V4.1. FIELD run 48226937352 verifies actual packaged GUI startup, CEF workspace and the 25-entry private picker profile. It is not an installer, public admission, or audio-hardware acceptance.

## Windows packaging boundary

This change closes the verified CEF handoff into Inno Setup: canonical runtime bytes and its pinned SDK/workspace evidence are checked before staging and each installed runtime is checked against the same Portable receipt after clean install and upgrade. Historical non-Browser packaging is still supported. Neither tag allowlist nor release-signing, physical, updater, rollback or channel policies change.

The public publisher currently admits historical beta.1 and beta.2, not a Browser-enabled successor. Do not recycle either tag or mark private FX as release-admitted. Freeze the exact new public profile, qualify clean setup and upgrade/rollback from published Beta.2, and use the existing owner release controller, attestation and Pages sync.

## Existing updater compatibility

The verified full FIELD is about 263 MB. Existing installed and portable updater code has a 200 MiB hard asset limit. Testing a newly compiled updater does not change the updater already installed on Beta.2. Do not assume that GitHub acceptance or a newer version tag means existing users can upgrade. Prefer a small core package and a separately verifiable, cached Browser runtime, with a complete manual-download bundle for offline use. A candidate needs real size, trust, unattended installation/rollback and first-launch resolution evidence before publication. No release or landing page change is made by this PR.

The split packaging utility can now extract byte-preserving core/runtime candidates
from the verified exact-source staging image. It rebuilds neither executable,
requires the pinned CEF inventory, and rejects either candidate above 200 MiB.
The core is marked `EXTERNAL_COMPONENT_REQUIRED`; it is not a full offline
release. The remaining integration is the attested runtime installer/client,
public tag admission and genuine updater/install/rollback testing.
