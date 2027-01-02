#!/usr/bin/env bash
# FREE ad-hoc signature, unnotarized macOS native test DMG.
set -euo pipefail
expected="${1:?expected SHA}" tag="${2:?prerelease tag}" out="${3:-dist-macos}"
profile="${4:-legacy}"
[[ "$profile" == legacy || ( "$profile" == native-candidate && "$tag" == v0.5.0-alpha.0 ) || ( "$profile" == native-beta14-port && "$tag" == v0.5.0-beta.14 && "$expected" == 143f15feff70b3a5f2502fc5002f3ea939635e61 ) || ( "$profile" == native-beta16-port && "$tag" == v0.5.0-beta.16 && "$expected" == 9f619e1419e548d98a4c67534086774663fbe596 ) || ( "$profile" == native-beta17-port && "$tag" == v0.5.0-beta.17 && "$expected" == 4105366b03eb4f3070d473c81cc837e4d79c35d4 ) || ( "$profile" == native-beta18-port && "$tag" == v0.5.0-beta.18 && "$expected" == e69d917573330e4532c0375e8d79beec0e539538 ) || ( "$profile" == native-beta19-port && "$tag" == v0.5.0-beta.19 && "$expected" == f84d8953051905c51b3686507a317512fe02f84f ) || ( "$profile" == native-beta20-port && "$tag" == v0.5.0-beta.20 && "$expected" == e097954190fc27fc5e437200efc12c635c8e9d0a ) ]] || exit 2
[[ "$expected" =~ ^[0-9a-f]{40}$ && ( "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-alpha\.[0-9]+$ || "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ) ]] || exit 2
[[ "$(uname -s)" == "Darwin" ]] || { echo "macOS runner required"; exit 2; }
[[ "$(git rev-parse HEAD)" == "$expected" ]] || { echo "Source SHA mismatch"; exit 2; }
app=""
for candidate in "build/ARMixConsole_artefacts/Release/AR MIX Studio.app" "build/ARMixConsole_artefacts/AR MIX Studio.app"; do
  [[ ! -d "$candidate" ]] || { app="$candidate"; break; }
done
[[ -n "$app" && -f "$app/Contents/Info.plist" ]] || { echo "Exact JUCE GUI app missing"; exit 2; }
plutil -lint "$app/Contents/Info.plist" >/dev/null
# CoreAudio input can be killed by TCC if NSMicrophoneUsageDescription is absent.
permission="$(/usr/libexec/PlistBuddy -c 'Print :NSMicrophoneUsageDescription' "$app/Contents/Info.plist" 2>/dev/null)" || { echo "Missing macOS microphone privacy prompt" >&2; exit 2; }
[[ -n "$permission" ]] || { echo "Empty macOS microphone privacy prompt" >&2; exit 2; }
bundle_exe="$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$app/Contents/Info.plist")"
[[ -f "$app/Contents/MacOS/$bundle_exe" ]] || { echo "Mac bundle executable missing"; exit 2; }
[[ "$(stat -f %z "$app/Contents/MacOS/$bundle_exe")" -ge 1048576 ]] || { echo "Native GUI too small"; exit 2; }
file -b "$app/Contents/MacOS/$bundle_exe" | grep -q 'Mach-O' || { echo "Not Mach-O app"; exit 2; }
archs="$(lipo -archs "$app/Contents/MacOS/$bundle_exe")"
# Gate exact universal executable: do NOT call arm64-only/x64-only packages universal.
if [[ " $archs " != *" arm64 "* || " $archs " != *" x86_64 "* ]]; then
  echo "Real macOS universal Mach-O (arm64 + x86_64) required; got: $archs" >&2
  exit 2
fi
arch=universal
if [[ "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  # Validate the actual Mach-O deployment target for both architectures;
  # a universal slice alone does not mean older macOS can launch it.
  for slice in arm64 x86_64; do
    build_info="$(xcrun vtool -arch "$slice" -show-build "$app/Contents/MacOS/$bundle_exe")"
    printf '%s\n' "$build_info"
    grep -Eq '^[[:space:]]*minos[[:space:]]+13\.3(\.0)?[[:space:]]*$' <<< "$build_info"
  done
fi
mkdir -p "$out"; out="$(cd "$out" && pwd)"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/ArSonMix"
cp -R "$app" "$tmp/ArSonMix/ArSonMix.app"
if [[ "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  plist="$tmp/ArSonMix/ArSonMix.app/Contents/Info.plist"
  /usr/libexec/PlistBuddy -c "Set :LSMinimumSystemVersion 13.3" "$plist" >/dev/null 2>&1 || /usr/libexec/PlistBuddy -c "Add :LSMinimumSystemVersion string 13.3" "$plist"
  plutil -lint "$plist"
fi
# The compiled app carries all original AGPL and third-party notices.
# Fail closed on missing bytes, without cluttering the tarball/DMG root.
python3 scripts/verify_embedded_legal.py --binary "$app/Contents/MacOS/$bundle_exe"
if [[ "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  python3 - "$app/Contents/MacOS/$bundle_exe" "$expected" <<'PY'
import pathlib,sys
assert ("0.5.0-dev+g"+sys.argv[2][:8]).encode() in pathlib.Path(sys.argv[1]).read_bytes(), "Compiled preview version mismatch"
PY
fi
cat > "$tmp/ArSonMix/README-TEST.txt" <<'INFO'
ArSonMix native macOS COMMUNITY TEST / NO PAID SIGNING.
This app has free ad-hoc code signing, not Apple Developer ID/notarization.
Drag ArSonMix.app to Applications; verify the published SHA256 checksum.
macOS Gatekeeper may block first launch. Try opening the app, then use
System Settings > Privacy & Security > Open Anyway only if you trust it.
NEVER disable Gatekeeper globally. Audio uses CoreAudio, not ASIO/WASAPI.
FactoryFX and licensed third-party VST3 are not bundled.
Back up Shows. Not certified for critical live performance.
INFO
if [[ "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  printf '\nPublic native platform preview from %s source; no internal Browser.\nBuild identity: 0.5.0-dev+g%s (exact source).\nBinary deployment target: macOS 13.3; older physical machines not yet tested.\n' "$tag" "${expected:0:8}" >> "$tmp/ArSonMix/README-TEST.txt"
fi
ln -s /Applications "$tmp/ArSonMix/Applications"
codesign --force --deep --sign - --timestamp=none "$tmp/ArSonMix/ArSonMix.app"
codesign --verify --deep --strict "$tmp/ArSonMix/ArSonMix.app"
asset="ArSonMix-${tag}-macOS-${arch}.dmg"
hdiutil create -quiet -ov -format UDZO -fs HFS+ -volname "ArSonMix Test" -srcfolder "$tmp/ArSonMix" "$out/$asset"
hdiutil verify "$out/$asset" >/dev/null
printf '%s  %s\n' "$(shasum -a 256 "$out/$asset" | cut -d' ' -f1)" "$asset" > "$out/SHA256SUMS-macOS.txt"
EXPECTED="$expected" TAG="$tag" ARCH="$arch" ASSET="$asset" OUTPUT="$out" PROFILE="$profile" python3 - <<'PY'
import hashlib,json,os,pathlib
out=pathlib.Path(os.environ["OUTPUT"]); asset=out/os.environ["ASSET"]
data={"schemaVersion":1,"platform":"macos","architecture":os.environ["ARCH"],"slices":["arm64","x86_64"],
      "sourceCommit":os.environ["EXPECTED"],"tag":os.environ["TAG"],
      "asset":asset.name,"assetSha256":hashlib.sha256(asset.read_bytes()).hexdigest(),
      "format":"native Mach-O .app in DMG","signing":"ad-hoc (free; NOT Developer ID)",
      "notarized":False,"guiAuthority":("native JUCE" if os.environ["PROFILE"] in ("native-candidate","native-beta14-port","native-beta16-port","native-beta17-port","native-beta18-port","native-beta19-port","native-beta20-port") else "/preview/"),
      "audioBackend":"CoreAudio","hardwareAudioFAT":"PENDING"}
if os.environ["PROFILE"] == "native-candidate":
    data["qualificationOnly"] = True
elif os.environ["PROFILE"] in ("native-beta14-port","native-beta16-port","native-beta17-port","native-beta18-port","native-beta19-port","native-beta20-port"):
    data.update({"qualificationOnly":False,"releaseProfile":"native-platform-preview",
                 "applicationVersion":"0.5.0-dev+g"+os.environ["EXPECTED"][:8],"browserWorkspace":False,
                 "minimumMacOSDeploymentTarget":"13.3","olderMacHardwareFAT":"PENDING"})
(out/"MACOS_PROVENANCE.json").write_text(json.dumps(data,indent=2,sort_keys=True)+"\n")
PY
echo "ARSONMIX_MACOS_NATIVE_PACKAGE_VERIFIED=$asset SHA=$expected"
