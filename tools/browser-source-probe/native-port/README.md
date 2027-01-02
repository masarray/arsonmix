# Native Brave Shields / CEF source compatibility preflight

This is a small, reproducible upstream-source audit, **not** a compiled
native Shields port. It does not modify the current BrowserRuntime or mixer,
change filter settings, clone Chromium, or run upstream code.

## Reproduce

From this directory, with Python 3.10+ and Git:

```sh
python3 -m unittest -v test_native_port_preflight.py
python3 native_port_preflight.py --fetch-pinned > report.json
# Alternatively, supply previously acquired exact files in repo-key/path layout:
python3 native_port_preflight.py --snapshot /path/to/source-snapshot --build-dir /path/to/build-volume
```

The lock file records exact Git commits, Git object IDs, SHA-256 and byte counts
for 176 files (1,670,373 bytes). Remote retrieval reads only pinned public
raw source URLs. The offline mode verifies the same bytes before auditing.
The script tests the actual Brave patch preimage, `git apply --check`, patch
application and exact upstream postimage in a temporary directory, leaving
the downloaded input unchanged. It inspects every configured CEF patch
for direct overlap with the selected target paths (including conditionally
applied patches). A pass is not full source compatibility.

## Measured on 2026-12-22 UTC

- Brave Core 1.98.64 commit `84c4b9af378e546d7f8ed4b52e0f7a6d0f0e45c7`
  targets Chromium 156.0.8078.80.
- CEF commit `69a489b1dd77e5af1f2523665120b4f882cd39d6` targets Chromium
  156.0.8078.129. Do **not** downgrade the shipping browser to the audited
  Brave version. These are historical source evidence, not the current
  supported/security-patched release selection.
- All eleven representative native patches (Canvas/WebAudio, Blink GN,
  renderer content settings, settings enums/registry/prefs, cookie policy,
  URL loader and WebSocket) applied to both pinned Chromium versions with
  the exact same upstream expected postimages: **22/22**.
- All 118 entries in the pinned CEF patch configuration checked; no direct
  path overlap with those eleven targets. Cross-file dependencies and
  the complete patch stack are not qualified.
- Host checked: Linux x86-64, 9 logical CPUs, 9.7 GiB physical RAM and
  17.5 GiB free disk; gclient, GN, Ninja and MSVC not present. CEF's
  documented Windows minimum is 16 GB RAM and 150 GB free disk. A complete
  custom Windows Chromium/CEF+Brave build cannot be done on this host.
  Use a dedicated Windows source-build machine with recommended initial
  planning capacity of at least 32 GiB RAM / 250 GiB free SSD, more if
  simultaneous build outputs or symbols are needed. This audit does not
  provision runners or incur extra costs.

## Architecture and native qualification

Keep CEF's existing windowless browser and single PCM capture boundary;
the mixer audio engine must not wait for Shields, renderer or browser
network operations. Keep the broker sandbox and signed/reproducible
runtime packaging. An independently audible external browser is not
an acceptable replacement.

Full port means rebasing the upstream Brave `chromium_src` overlays,
Chromium patches, GN dependencies, generated Mojo interfaces and profile
services on a single compatible, security-current Chromium revision,
alongside CEF's complete patch set, then compiling the native boundary.
A linked adblock-rust matcher alone is not the full Shields runtime.
In particular the upstream Blink execution-context/cache and browser
content-settings registry/policy paths are part of fingerprint protection,
not an injectable look-alike implementation. Do not add JS UA/fingerprint
spoofing to simulate missing native features.

The shipping adapter must read back real native/effective setting state
before enabling each GUI control. Native qualification should exercise:
site and global Shields settings and inheritance; request blocking,
cosmetic/scriptlet/list component updates; fingerprint behavior in renderer
contexts and isolated profiles; JavaScript control, third-party cookie /
ephemeral storage policy and site-data deletion; reload/navigation and
runtime restart; CEF offscreen rendering and exactly one audible PCM route;
startup performance and audio continuity across settings changes.
Live YouTube playback remains a separate physical acceptance test.
Do not label the resulting product "full Brave Shields" on a source-only pass.

Upstream pinned references:
- [Brave Chromium pin](https://github.com/brave/brave-core/blob/84c4b9af378e546d7f8ed4b52e0f7a6d0f0e45c7/package.json)
- [Brave native patch set](https://github.com/brave/brave-core/tree/84c4b9af378e546d7f8ed4b52e0f7a6d0f0e45c7/patches)
- [Brave Chromium overlays](https://github.com/brave/brave-core/tree/84c4b9af378e546d7f8ed4b52e0f7a6d0f0e45c7/chromium_src)
- [CEF Chromium pin](https://github.com/chromiumembedded/cef/blob/69a489b1dd77e5af1f2523665120b4f882cd39d6/CHROMIUM_BUILD_COMPATIBILITY.txt)
- [CEF patch configuration](https://github.com/chromiumembedded/cef/blob/69a489b1dd77e5af1f2523665120b4f882cd39d6/patch/patch.cfg)
