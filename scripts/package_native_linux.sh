#!/usr/bin/env bash
# Exact-source, unsigned Linux x86_64 release package: NO CTest binary is eligible.
set -euo pipefail
expected="${1:?expected 40-char SHA}" tag="${2:?prerelease tag}" out="${3:-dist-linux}"
profile="${4:-legacy-alpha}"
[[ "$profile" == legacy-alpha || ( "$profile" == native-candidate && "$tag" == v0.5.0-alpha.0 ) || ( "$profile" == native-beta14-port && "$tag" == v0.5.0-beta.14 && "$expected" == 143f15feff70b3a5f2502fc5002f3ea939635e61 ) || ( "$profile" == native-beta16-port && "$tag" == v0.5.0-beta.16 && "$expected" == 9f619e1419e548d98a4c67534086774663fbe596 ) || ( "$profile" == native-beta17-port && "$tag" == v0.5.0-beta.17 && "$expected" == 4105366b03eb4f3070d473c81cc837e4d79c35d4 ) || ( "$profile" == native-beta18-port && "$tag" == v0.5.0-beta.18 && "$expected" == e69d917573330e4532c0375e8d79beec0e539538 ) || ( "$profile" == native-beta19-port && "$tag" == v0.5.0-beta.19 && "$expected" == f84d8953051905c51b3686507a317512fe02f84f ) || ( "$profile" == native-beta20-port && "$tag" == v0.5.0-beta.20 && "$expected" == e097954190fc27fc5e437200efc12c635c8e9d0a ) ]] || { echo "Unknown Linux package profile"; exit 2; }
[[ "$expected" =~ ^[0-9a-f]{40}$ && ( "$tag" =~ ^v[0-9]+\.[0-9]+\.[0-9]+-alpha\.[0-9]+$ || "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ) ]] || exit 2
[[ "$(uname -s)" == "Linux" && "$(uname -m)" == "x86_64" ]] || { echo "Linux x86_64 required"; exit 2; }
[[ "$(git rev-parse HEAD)" == "$expected" ]] || { echo "Source SHA mismatch"; exit 2; }
exe=""
for candidate in "build/ARMixConsole_artefacts/Release/AR MIX Studio" "build/ARMixConsole_artefacts/AR MIX Studio"; do
  [[ ! -f "$candidate" ]] || { exe="$candidate"; break; }
done
[[ -n "$exe" && -x "$exe" ]] || { echo "Exact JUCE GUI executable missing"; exit 2; }
[[ "$(stat -c %s "$exe")" -ge 1048576 ]] || { echo "Native GUI too small"; exit 2; }
file -b "$exe" | grep -Eq '^ELF 64-bit.*x86-64' || { echo "Not ELF x86_64"; exit 2; }
readelf -h "$exe" | grep -q 'Machine:.*Advanced Micro Devices X86-64'
deps="$(ldd "$exe")"
if printf '%s\n' "$deps" | grep -q 'not found'; then echo "$deps"; exit 2; fi
if [[ "$profile" == native-candidate || "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  # An ldd result from the development host is not a cold-launch qualification.
  if grep -Eqi 'lib(webkit|javascriptcore|gtk)' <<< "$deps"; then
    echo "WebView library linked into the native-only Linux candidate"
    echo "$deps"
    exit 2
  fi
fi
mkdir -p "$out"; out="$(cd "$out" && pwd)"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp/ArSonMix"
cp "$exe" "$tmp/ArSonMix/ArSonMix"
# The compiled app carries all original AGPL and third-party notices.
# Fail closed on missing bytes, without cluttering the tarball/DMG root.
python3 scripts/verify_embedded_legal.py --binary "$exe"
if [[ "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  python3 - "$exe" "$expected" <<'PY'
import pathlib,sys
assert ("0.5.0-dev+g"+sys.argv[2][:8]).encode() in pathlib.Path(sys.argv[1]).read_bytes(), "Compiled preview version mismatch"
PY
fi
runtime='Ubuntu 24.04 x86_64 WebKitGTK 4.1/ALSA/JACK'
gui='/preview/'
if [[ "$profile" == native-candidate || "$profile" == native-beta14-port || "$profile" == native-beta16-port || "$profile" == native-beta17-port || "$profile" == native-beta18-port || "$profile" == native-beta19-port || "$profile" == native-beta20-port ]]; then
  runtime='Ubuntu 24.04 x86_64 with X11/XWayland and ALSA'
  gui='Native JUCE mixer'
  cat > "$tmp/ArSonMix/README-TEST.txt" <<'INFO'
ArSonMix Linux x86_64 native mixer preview.
Extract the archive, then open the ArSonMix executable. If your file manager
requires it, enable permission to run as a program in the file's Properties.
Target: Ubuntu 24.04 LTS with an X11 session or XWayland and ALSA.
Test at low volume. Windows drivers and the Windows Browser Runtime are not
included. This package does not certify physical device or plug-in compatibility.
INFO
  if [[ "$profile" == native-candidate ]]; then
    printf '\nPrivate qualification only; not for public distribution.\n' >> "$tmp/ArSonMix/README-TEST.txt"
  else
    printf '\nPublic native platform preview from %s source; no internal Browser.\nBuild identity: 0.5.0-dev+g%s (exact source).\nFor Ubuntu 24.04 minimal installations, missing runtime libraries can be\ninstalled from the official repositories with:\nsudo apt install libasound2t64 libfreetype6 fontconfig fonts-dejavu-core libx11-6 libxext6 libxinerama1 libxrandr2 libxcursor1 libxrender1 libxcomposite1 libxi6 libgl1\nNo compiler, WebKit or root permissions are needed to run ArSonMix.\n' "$tag" "${expected:0:8}" >> "$tmp/ArSonMix/README-TEST.txt"
  fi
else
cat > "$tmp/ArSonMix/README-TEST.txt" <<'INFO'
ArSonMix native Linux alpha; UNSIGNED OPEN-SOURCE TEST BUILD.
Extract and run ./ArSonMix (chmod +x ArSonMix if needed).
Target: Ubuntu 24.04 x86_64 with GTK3, WebKitGTK 4.1, ALSA and JACK.
Audio via actual ALSA/JACK device, not ASIO/WASAPI.
Exact approved embedded /preview/ GUI with native JUCE mixer; no extra GUI.
External VST3 and optional FactoryFX are NOT bundled.
Back up Shows. Not certified for critical live performance.
INFO
fi
asset="ArSonMix-${tag}-Linux-x86_64.tar.gz"
tar -czf "$out/$asset" -C "$tmp" ArSonMix
printf '%s  %s\n' "$(sha256sum "$out/$asset" | cut -d' ' -f1)" "$asset" > "$out/SHA256SUMS-Linux.txt"
EXPECTED="$expected" TAG="$tag" EXE="$exe" RUNTIME="$runtime" GUI="$gui" PROFILE="$profile" ASSET="$asset" OUTPUT="$out" python3 - <<'PY'
import hashlib,json,os,pathlib,re,subprocess
out=pathlib.Path(os.environ["OUTPUT"]); exe=pathlib.Path(os.environ["EXE"])
asset=out/os.environ["ASSET"]
data={"schemaVersion":1,"platform":"linux","architecture":"x86_64",
      "sourceCommit":os.environ["EXPECTED"],"tag":os.environ["TAG"],
      "asset":asset.name,"assetSha256":hashlib.sha256(asset.read_bytes()).hexdigest(),
      "executableSha256":hashlib.sha256(exe.read_bytes()).hexdigest(),
      "format":"ELF-64 in tar.gz","signing":"none",
      "runtime":os.environ["RUNTIME"],
      "guiAuthority":os.environ["GUI"],"hardwareAudioFAT":"PENDING"}
if os.environ["PROFILE"] == "native-candidate":
    data["qualificationOnly"] = True
elif os.environ["PROFILE"] in ("native-beta14-port","native-beta16-port","native-beta17-port","native-beta18-port","native-beta19-port","native-beta20-port"):
    data.update({"qualificationOnly":False,"releaseProfile":"native-platform-preview",
                 "applicationVersion":"0.5.0-dev+g"+os.environ["EXPECTED"][:8],"browserWorkspace":False,
                 "testedRuntimeBaseline":"Ubuntu 24.04 x86_64","olderDistributionFAT":"PENDING"})
    symbols=subprocess.check_output(["readelf","--version-info",str(exe)],text=True)
    versions={tuple(map(int,v.split("."))) for v in re.findall(r"GLIBC_([0-9]+(?:\.[0-9]+)+)\b",symbols)}
    if not versions: raise ValueError("Missing glibc version requirement")
    data["maximumRequiredGlibcSymbolVersion"]=".".join(map(str,max(versions)))
(out/"LINUX_PROVENANCE.json").write_text(json.dumps(data,indent=2,sort_keys=True)+"\n")
PY
echo "ARSONMIX_LINUX_NATIVE_PACKAGE_VERIFIED=$asset SHA=$expected"
