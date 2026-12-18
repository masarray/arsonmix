#!/usr/bin/env bash
# Exercise the actual shipped app bytes from a freshly mounted DMG.
# This is a GUI-only candidate probe, not a Gatekeeper/CoreAudio receipt.
set -euo pipefail
dmg="${1:?native candidate DMG}"
report="${2:?startup evidence directory}"
expected="${3:?expected source SHA}"
[[ "$(uname -s)" == Darwin && "$expected" =~ ^[0-9a-f]{40}$ ]]
[[ -f "$dmg" && ! -e "$report/native-startup.json" && ! -e "$report/native-startup.png" ]]
mkdir -p "$report"
report="$(cd "$report" && pwd)"
scratch="$(mktemp -d)"
mount="$scratch/mount"
mkdir "$mount"
mounted=false
pid=""
cleanup() {
  if [[ -n "$pid" ]] && kill -0 "$pid" 2>/dev/null; then
    kill -KILL "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
  fi
  if "$mounted"; then
    hdiutil detach "$mount" >/dev/null || { echo 'Failed to detach candidate DMG' >&2; return 1; }
  fi
  rm -rf "$scratch"
}
trap cleanup EXIT
hdiutil attach -quiet -readonly -nobrowse -mountpoint "$mount" "$dmg"
mounted=true
# Copy like a user installing to Applications; no mutation of signed bundle.
app="$scratch/ArSonMix.app"
ditto "$mount/ArSonMix.app" "$app"
codesign --verify --deep --strict "$app"
usage="$(/usr/libexec/PlistBuddy -c 'Print :NSMicrophoneUsageDescription' "$app/Contents/Info.plist")"
[[ -n "$usage" ]]
bundle_exe="$(/usr/libexec/PlistBuddy -c 'Print CFBundleExecutable' "$app/Contents/Info.plist")"
exe="$app/Contents/MacOS/$bundle_exe"
# -verify_arch consumes all remaining arguments on Apple's lipo.
lipo "$exe" -verify_arch arm64 x86_64
for arch in arm64 x86_64; do
  xcrun vtool -arch "$arch" -show-build "$exe" > "$report/deployment-$arch.txt"
done
token="$(uuidgen | tr '[:upper:]' '[:lower:]')"
mkdir -p "$scratch/runtime-tmp"
/usr/bin/env TMPDIR="$scratch/runtime-tmp" ARMIX_NATIVE_VISUAL_PROBE="$token" ARMIX_NATIVE_STARTUP_EVIDENCE="$report" \
  "$exe" --native-field-visual-check >"$report/macos-launch.log" 2>&1 &
pid=$!
for (( n=0; n<60; n++ )); do
  if ! kill -0 "$pid" 2>/dev/null; then
    wait "$pid"
    pid=""
    break
  fi
  sleep 1
done
[[ -z "$pid" ]] || { echo 'Timed out waiting for normal app exit' >&2; exit 1; }
python3 - "$report" "$expected" <<'PY'
import json, pathlib, sys
report = pathlib.Path(sys.argv[1])
receipt = json.loads((report / "native-startup.json").read_text(encoding="utf-8"))
assert receipt["sourceCommit"] == sys.argv[2], receipt
assert receipt["macPackageVisualProbe"] is True, receipt
assert receipt["audioDeviceOpened"] is False, receipt
assert receipt["renderer"] == "NATIVE_JUCE_PRIMARY" and receipt["nativeShowing"] is True, receipt
assert receipt["legacyShowing"] is False and receipt["browserCreated"] is False, receipt
assert receipt["visibleStrips"] > 0, receipt
assert receipt["width"] > 0 and receipt["height"] > 0, receipt
assert (report / "native-startup.png").read_bytes().startswith(b"\x89PNG\r\n\x1a\n")
PY
printf 'ARSONMIX_MACOS_DMG_GUI_PROBE_PASS %s\n' "$expected"
