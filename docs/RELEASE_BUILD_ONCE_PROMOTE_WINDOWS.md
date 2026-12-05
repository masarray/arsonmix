# Windows: build once, test, publish exactly those files

Development keeps the existing Fast Portable workflow. On normal changes, run the fast contracts and use targeted PCM/UI or the affected feature's Windows checks when needed. The owner tests actual audio devices, session behavior, and editor use on a matching Portable package. A Fast Portable output never enters the public updater or landing pages.

## Candidate and release lanes

1. On a protected, exact shipping ref, an owner command in #450 requests `/arsonmix-prepare <tag> <40-char SHA>` for a tag the repository already admits. It runs the official Windows configuration and existing build/test/installer gates once, at the *shipping version*. It creates no tag, Release, or landing-page update.
2. CI uploads **only** an encrypted bundle and an attested receipt. Setup and Portable are already their final exact bytes; the owner can open the verified package through the existing private CMS handoff. The separate publisher key is not on the build runner. The receipt pins preparation run, tag, source and the decrypted ZIP digest.
3. Once the owner has tested that candidate, `/arsonmix-promote <tag> <40-char SHA> <prepare run ID>` selects the exact successful preparation. The isolated publisher checks the actual run workflow/ref, both attestations, the fixed file set, the decrypted bundle digest and every release asset. No compiler job runs. It uses the normal draft upload, verifies the uploaded digests, then publishes and refreshes GitHub Pages and Cloudflare. It neither overwrites releases nor changes a candidate after testing.

If source, tag, installer, accepted GUI, or dependencies change, prepare again on the new reviewed source. Live feed policies and published URLs are unchanged. Prepare and promote cannot mix with the legacy one-step ship for the same tag. Integrating this future lane does **not** relabel or promote the current private Beta.0.

## Activation before the first use

Do not merge this on top of an in-flight release or assume environment configuration exists. Configure a GitHub protected environment called `arsonmix-windows-publication` with the team's reviewer rules and exact protected release branch restrictions. Generate a dedicated publisher certificate and key using the project's approved key management. Put the public certificate in the repository variable `ARSONMIX_RELEASE_ESCROW_PUBLIC_CERT_DER_B64`; allow only this environment to access the corresponding private key secret `ARSONMIX_RELEASE_ESCROW_PRIVATE_KEY_PEM`. The owner certificate remains separate. No key material belongs in issues, PRs, Actions artifacts, or the repository.

Before allowing a real tag, run an isolated test dispatch against a controlled, nonpublishing candidate with both recipients; verify only encrypted files are downloadable and that the owner and publisher extract matching bytes. Confirm the protected publisher environment and attestation checks behave as intended and show that the promotion stage allocates no Windows runner. The one-step ship remains supported while the next release lane is being deployed.
