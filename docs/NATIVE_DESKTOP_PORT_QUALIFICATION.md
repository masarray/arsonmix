# Linux and macOS native distribution

Windows Native Beta.7 is independent. Do not replace or re-tag it to ship these ports. The earlier community-preview installers are not the current native mixer.

## Candidate

Use the protected `/arsonmix-port <linux|macos> <branch> <exact SHA>` control comment with one job per OS. A qualification run has no release tag and does not publish. Its executable reports the actual development SHA. The internal package tag is a verification fixture, not a version to advertise.

- Linux: start with Ubuntu 24.04 x86-64. The native mixer does not depend on WebKitGTK. Check the **extracted distribution package** in an unmodified runtime baseline, not only the copy on a developer machine. State the tested OS and the runtime dependencies explicitly; do not imply all distributions or ARM systems.
- macOS: verify that both Apple Silicon and Intel slices exist. Mount the DMG, copy the app, and launch it with its expected microphone usage description. Record the minimum OS in the actual Mach-O; do not infer the minimum supported version from the CI runner. An ad-hoc build is for internal qualification only.
- Both: keep Windows BrowserRuntime out of this build. Check normal mixer startup, then test input/output, Player to MAIN, FX and reopening a saved mix on the supported OS. The core PCM fixtures do not prove physical I/O or identical feature sets.

## Public delivery

Publish each OS independently only after the intended package and in-scope audio path pass on that OS. For macOS direct distribution, use Developer ID, notarize, staple and verify the downloaded package with Gatekeeper enabled; do not ask the public to disable OS protections. Use installer/package checksums, exact-source provenance and notices. Update the landing catalog only after the corresponding verified release is available. Do not use the historical matching-Windows-alpha upload path for new native candidates.
