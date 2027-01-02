# ArSonMix open-source native test releases — Windows, Linux and macOS

**Policy:** three genuine JUCE desktop targets, one exact built-in /preview/ GUI, one PCM routing authority. Shipping the Windows EXE as a renamed Mac/Linux download is forbidden. First-party FactoryFX and licensed commercial vendor VST3 are optional and **not bundled** unless approved upstream.

## No commercial signing cost

| OS | Public-test asset | Signing/distribution | First-run guidance |
| --- | --- | --- | --- |
| Windows x64 | `Windows-x64-Setup.exe` and `Windows-x64-Portable.zip` | Existing verified Inno Setup pipeline; unchanged | Download from official landing; always verify published SHA256. |
| Linux x86_64 | `Linux-x86_64.tar.gz` containing a native ELF | No commercial signing | Extract; `chmod +x ArSonMix` if necessary. Requires Ubuntu 24.04-compatible GTK3, WebKitGTK 4.1, ALSA/JACK system libraries. |
| macOS universal (Intel + Apple Silicon) | `macOS-universal.dmg` with an actual dual-architecture native JUCE .app | FREE **ad-hoc codesign** `codesign --sign -`; **no** paid Apple Developer ID, certificate or notarization | Expect possible Gatekeeper warning. Verify SHA256 and trusted source; try opening, then **System Settings → Privacy & Security → Open Anyway** if comfortable. **Do not disable Gatekeeper globally.** |

An ad-hoc signature only satisfies code-integrity requirements; it does **not** authenticate the author or provide Apple notarization. Some configurations may still block execution. No claims of a universally seamless installation, Apple certification, or physical hardware audio FAT.

## One owner comment = at most one native OS runner

The only dispatch surface is issue [#450](https://github.com/masarray/arsonmix/issues/450), with an authenticated repository OWNER comment. Existing Windows release command remains unchanged:

```text
/arsonmix-release v0.5.0-alpha.5 <exact-40-character-releases/alpha/v0.5.0-alpha.5-HEAD-SHA>
```

For portability and packaging qualification **without publishing**, on a development branch:

```text
/arsonmix-port linux feat/native-linux-macos-owner-release-20261108 <exact-current-branch-HEAD-SHA>
/arsonmix-port macos feat/native-linux-macos-owner-release-20261108 <exact-current-branch-HEAD-SHA>
```

After Windows alpha.5 exists at **the identical SHA** and both source and release notes are reconciled, an agent may request ONE public OS build+publish per platform:

```text
/arsonmix-publish linux v0.5.0-alpha.5 <exact-40-character-Windows-release-SHA>
/arsonmix-publish macos v0.5.0-alpha.5 <exact-40-character-Windows-release-SHA>
```

The controller checks exact release branch, HEAD lease, OWNER identity, deduplicated comment and existing same-platform workflow runs. A different-SHA release, any prior platform asset, or a failed identical-SHA build **cannot be rebuilt blindly**. It requires a real fix and a new exact-SHA release candidate. There is **no push, cron, PR-ready, OS matrix or nightly production runner**. Main branch safety checks continue as normal, but no three-platform release job launches on ordinary commits.

## Release gates and end-user experience

1. Static portability and owner-auth contracts run cheaply in the PR. The code maps Windows to WebView2 and ASIO/WASAPI, macOS to WKWebView and CoreAudio, and Linux to WebKitGTK with ALSA/JACK. This is **one** embedded approved GUI and **one** JUCE device/callback authority.
2. OS-specific one-time native CMake configure/build and full CTest on pinned JUCE 8.0.15. This requires actual source compilation, not a source-only simulation or Windows binary.
3. Linux packaging verifies the executable is an actual x86_64 ELF, checks dynamic libraries, and creates a TAR archive with SHA256 and `LINUX_PROVENANCE.json`. macOS packaging verifies both ARM64 and x86_64 Mach-O slices and Info.plist in one universal .app, applies a free ad-hoc signature, checks it, verifies a real DMG, and writes `MACOS_PROVENANCE.json`. Platform-specific checksum manifests preserve the immutable Windows `SHA256SUMS.txt`.
4. Source-identity gate requires **the Windows public release already published** and its immutable target SHA exactly matching the compiled OS source. Never replace existing assets; append only real native assets and OS provenance to the same prerelease.
5. Refresh the same-origin `release-catalog.json` on the official landing site only after successful upload. Browser links download direct immutable GitHub binaries; unsupported OS remains unavailable. A Pages refresh problem is not a reason to rebuild an already published OS binary.
6. **Physical user audio FAT remains pending** until humans test actual interfaces, CoreAudio/ALSA routing, FX behavior, recovery and signal monitoring. Alpha is experimental; don't use for critical live performances.

## CI cost contract

**Development:** small fast Ubuntu contracts on relevant PR changes. **Major port milestone:** one opt-in Linux full-native job; independently one macOS job only if warranted. **Public distribution:** after same-source Windows release, exactly one owner-comment OS publisher per platform; no extra qualification rebuild for the same public SHA. One Pages refresh per real asset upload, not on every source commit.

If native compilation, runtime dependencies, notarization-sensitive operation, packaging, integrity or release upload fails, report the exact failing step honestly and keep its landing download disabled. Never lower the gate to claim a successful release.

## Native platform preview for Beta.14 (26 Dec 2026)

The already-published Windows Beta.14 tag remains frozen at `143f15feff70b3a5f2502fc5002f3ea939635e61`. The native Linux/macOS previews may be appended to that release only from this **identical product source**, using the separately reviewed `native-beta14-port-publish.yml` orchestration on main. The native profile is the qualified JUCE mixer without legacy WebView or Windows-only CEF; it does not claim the Windows FX inventory or browser parity. Its compiled About identity remains `0.5.0-dev+g143f15fe`, explicitly documented in the package and provenance. This is a community preview attached to the actual Beta.14 source release, not the Windows Beta executable or synthetic qualification alpha.0. The detached orchestration commit is recorded by GitHub attestation; the product SHA is recorded separately in the package. The exact published Windows bytes must remain unchanged.

Owner-only controls remain `/arsonmix-publish linux v0.5.0-beta.14 143f15feff70b3a5f2502fc5002f3ea939635e61` and equivalent macos. Both use the real native build, four focused core CTests, actual archived ELF startup on a clean Ubuntu 24.04 environment or mounted universal DMG startup, and separate write-only promotion after verifying exact package hashes. macOS is ad-hoc signed, not notarized; physical hardware FAT remains pending. No old alpha asset is renamed, no Windows artifact is rebuilt, and historical alpha paths are unchanged.

Compatibility: the Mac preview explicitly targets macOS 13.3 for both architectures, records the real Mach-O minimum and writes the matching bundle minimum; actual startup is on the CI macOS 15 host, not proof of macOS 13.3 field operation. Linux records maximum required glibc symbols and includes runtime-only package guidance; Ubuntu 24.04 is the validated baseline. For broader distro support, [AppImage upstream best practices](https://docs.appimage.org/reference/best-practices.html) recommend building against the oldest supported distribution and bundling only non-system dependencies. For normal online macOS installation, [Apple Developer ID and notarization](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution) are required; no certificate is currently configured. The native preview does not pretend an ad-hoc signature meets that requirement.

The exact Beta.14 native compile at macOS 12.0 failed because `PlayerMediaMetadata.h` uses floating-point `std::to_chars`, declared available from macOS 13.3 by the SDK. The corrected native publisher targets 13.3, and must verify both Mach-O slices and actual DMG launch before publication. A future product source release may implement a compatible formatter for older targets. Retry requires an explicit owner command `... retry <reviewed-current-main-sha>` and a failed prior attempt; no active, successful, already-uploaded or same-orchestration retry is allowed.
