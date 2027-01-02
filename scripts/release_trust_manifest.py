#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Exact release asset manifest; streamed hashes, no extraction or execution.
File-level inventory is not a complete transitive binary dependency SBOM.
"""
import argparse
import hashlib
import json
import re
import stat
import subprocess
import zipfile
from pathlib import Path, PurePosixPath

SHA = re.compile(r"[0-9a-f]{40}")
TAG = re.compile(r"v[0-9]+\.[0-9]+\.[0-9]+-alpha\.[0-9]+")
M9_BETA = "v0.5.0-beta.1"
WEBVIEW_BETA = "v0.5.0-beta.2"
BROWSER_BETA = "v0.5.0-beta.3"
BROWSER_SETUP_BETA = "v0.5.0-beta.4"
BROWSER_HOTFIX_BETA = "v0.5.0-beta.5"
AUDIO_IO_BETA = "v0.5.0-beta.6"
BROWSER_SETUP_BETAS = (BROWSER_SETUP_BETA, BROWSER_HOTFIX_BETA, AUDIO_IO_BETA)
BROWSER_BETAS = (BROWSER_BETA, *BROWSER_SETUP_BETAS)
WINDOWS_BETAS = (M9_BETA, WEBVIEW_BETA, *BROWSER_BETAS)
NATIVE_PORT_SOURCES = {"v0.5.0-beta.14": "143f15feff70b3a5f2502fc5002f3ea939635e61",
                       "v0.5.0-beta.16": "9f619e1419e548d98a4c67534086774663fbe596",
                       "v0.5.0-beta.17": "4105366b03eb4f3070d473c81cc837e4d79c35d4",
                       "v0.5.0-beta.18": "e69d917573330e4532c0375e8d79beec0e539538",
                       "v0.5.0-beta.19": "f84d8953051905c51b3686507a317512fe02f84f",
                       "v0.5.0-beta.20": "e097954190fc27fc5e437200efc12c635c8e9d0a"}
WEBVIEW_INVENTORY = "webview-full-fx-inventory.json"
WEBVIEW_PHYSICAL_BASELINE = "30d588fc03f8e4fe86281c7fe5b8b7df8bb3bda6"
UPDATE_LIMIT = 200 * 1024**2
BROWSER_SDK = "fe7827c942d14b1871d21b25cc787650bfa8eb4c3f4b4f9e50a5c8b66642936e"
WEBVIEW_FX = (
    "KeyControl", "Parametric EQ", "Graphic EQ 31", "Compressor", "Limiter",
    "Auto Ducker", "Anti Noiz", "AntiVals", "RappSon Smart", "Harmonice",
    "Harmony V2", "Vocal Delay (legacy recall)", "Vocal Delay",
    "Vocal Delay Return", "Reverb-Sis", "Reverb-Sis Return", "8D-SonKu",
    "ImmerSIB", "Guitar FX Rig", "de-Ezzer", "Enhancer",
)
BROWSER_WEBVIEW_FX = tuple("Vocal Throw" if name == "Vocal Delay (legacy recall)" else name for name in WEBVIEW_FX)
BROWSER_SETUP_WEBVIEW_FX = (*BROWSER_WEBVIEW_FX, "ArSon Bender FLUX")
# Inventory identity only: does not add Beta.7 to the existing publisher.
NATIVE_BETA7_WINDOWS_FX = (*BROWSER_SETUP_WEBVIEW_FX, "Multiband Dynamics")
M9_SOURCE = "CORRESPONDING_SOURCE.json"
M9_EXTERNAL = (
    ("AntiVals", "masarray/antivals", "91fc3db70b5ba1d628a1979965f3864937f241d0"),
    ("JUCE", "juce-framework/JUCE", "91ad83ae34a81e0833b1a2b0866f54846370ae53"),
    ("ArSonEQ", "masarray/arson-eq", "1f9513d75faea306e06bafd7b68119d4b8bef276"),
    ("ArSonComp", "masarray/arson-comp", "b1a8452a238bb237215788ed71b19e6e9d6c5f68"),
    ("ArSonVerb", "masarray/arsonverb", "4c65f369348790bb6da7465deaffc2b3921fdeee"),
)
HEX = re.compile(r"[0-9a-f]{64}")
BLOCK = 1024 * 1024
MAX_METADATA = 4 * 1024 * 1024
MAX_FILES = 4096
MAX_EXPANDED = 8 * 1024**3

def digest(stream):
    h = hashlib.sha256()
    while chunk := stream.read(BLOCK):
        h.update(chunk)
    return h.hexdigest()

def file_hash(path):
    with path.open("rb") as stream:
        return digest(stream)

def json_file(path):
    if path.stat().st_size > MAX_METADATA:
        raise ValueError("Metadata too large: " + path.name)
    return json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique_object)

def m9_source_inventory(sha, tag=M9_BETA):
    if not SHA.fullmatch(sha) or tag not in WINDOWS_BETAS:
        raise ValueError("Corresponding source requires an exact Windows beta commit")
    return {
        "schema": ("arsonmix.m9-corresponding-source.v1" if tag == M9_BETA
                   else "arsonmix.webview-corresponding-source.v1"),
        "tag": tag,
        "sourceCommit": sha,
        "components": [
            {"name": name, "repository": "https://github.com/" + repo,
             "commit": commit, "source": f"https://github.com/{repo}/archive/{commit}.tar.gz"}
            for name, repo, commit in (("ArSonMix", "masarray/arsonmix", sha), *M9_EXTERNAL)
        ],
        "buildRecipe": f"https://github.com/masarray/arsonmix/blob/{sha}/.github/workflows/alpha-preview-publish.yml",
        "licenseNotices": f"https://github.com/masarray/arsonmix/blob/{sha}/LICENSE-NOTICE.txt",
        "measuredSpatialData": f"https://github.com/masarray/arsonmix/blob/{sha}/docs/THIRD_PARTY_8D_SONKU_HRTF.md",
        "factoryLock": f"https://github.com/masarray/arsonmix/blob/{sha}/config/factoryfx-approved-releases.json",
        "separateDependencies": ["Microsoft.Web.WebView2 SDK 1.0.3485.44", "VB-CABLE standard package (optional driver)"]
        + ([f"CEF 156.0.34+g69a489b / Chromium 156.0.8078.129 SDK SHA-256 {BROWSER_SDK}",
            "CEF source https://github.com/chromiumembedded/cef/tree/69a489b",
            "Chromium source https://chromium.googlesource.com/chromium/src/+/refs/tags/156.0.8078.129/"]
           if tag in BROWSER_BETAS else []),
    }


def layout(platform, tag):
    prefix = f"ArSonMix-{tag}-"
    if platform == "windows":
        binaries = [prefix + "Windows-x64-" + x for x in ("Setup.exe", "Setup.zip", "Portable.zip")]
        if tag in BROWSER_SETUP_BETAS:
            binaries = binaries[:1]
        if tag == BROWSER_BETA:
            binaries.append(prefix + "Windows-x64-BrowserRuntime.zip")
        metadata = ["BUILD_PROVENANCE.json", "INSTALLER_PROVENANCE.json",
                    "FACTORYFX_STAGE_REPORT.json"]
        if tag in WINDOWS_BETAS:
            metadata.append(M9_SOURCE)
        return binaries, metadata, "SHA256SUMS.txt"
    if platform == "linux":
        return [prefix + "Linux-x86_64.tar.gz"], ["LINUX_PROVENANCE.json"], "SHA256SUMS-Linux.txt"
    if platform == "macos":
        return [prefix + "macOS-universal.dmg"], ["MACOS_PROVENANCE.json"], "SHA256SUMS-macOS.txt"
    raise ValueError("Unsupported platform")

def unique_object(pairs):
    out = {}
    for key, value in pairs:
        if key in out:
            raise ValueError("Duplicate JSON metadata key")
        out[key] = value
    return out

def safe_member_part(part):
    # Windows aliases and reserved names are unsafe even when validation
    # runs on Ubuntu; reject before a user extracts a portable ZIP.
    if (not part or part in (".", "..") or part[-1] in " ." or
            any(ord(c) < 32 or c in '<>:"|?*' for c in part)):
        return False
    stem = part.split(".", 1)[0].rstrip(" ").upper()
    return not (stem in {"CON", "PRN", "AUX", "NUL"} or
                re.fullmatch(r"(?:COM|LPT)[1-9¹²³]", stem))

def zip_inventory(path):
    # Enumerate and hash actual portable ZIP members without extracting them.
    rows, seen, expanded = [], set(), 0
    with zipfile.ZipFile(path) as archive:
        infos = archive.infolist()
        if len(infos) > MAX_FILES:
            raise ValueError("Portable ZIP member limit exceeded")
        for info in infos:
            name = info.filename
            normalized = name.rstrip("/")
            parts = normalized.split("/")
            if (not normalized or name.startswith("/") or "\\" in name or
                    any(not safe_member_part(x) for x in parts) or
                    PurePosixPath(normalized).is_absolute()):
                raise ValueError("Unsafe portable ZIP member")
            key = normalized.casefold()
            if key in seen:
                raise ValueError("Duplicate portable ZIP member")
            seen.add(key)
            if stat.S_ISLNK(info.external_attr >> 16):
                raise ValueError("Portable ZIP symlink rejected")
            if info.is_dir():
                continue
            expanded += info.file_size
            if expanded > MAX_EXPANDED:
                raise ValueError("Portable ZIP expansion limit exceeded")
            with archive.open(info) as stream:
                sha256 = digest(stream)
            rows.append({"path": normalized, "bytes": info.file_size, "sha256": sha256})
    if not rows:
        raise ValueError("Empty portable ZIP")
    # Reject file-as-parent ambiguity, including case-folded aliases.
    files = {row["path"].casefold() for row in rows}
    for name in seen:
        parts = name.split("/")
        if any("/".join(parts[:i]) in files for i in range(1, len(parts))):
            raise ValueError("Portable ZIP file/directory collision")
    return sorted(rows, key=lambda row: row["path"])

def browser_assets(root, binary, hashes, build, installer, portable, sha):
    if any((root / name).stat().st_size > UPDATE_LIMIT for name in binary):
        raise ValueError("Browser beta asset exceeds the existing updater ceiling")
    if any(row["path"].casefold().startswith("browserruntime/") for row in portable):
        raise ValueError("Browser runtime must not be written into managed Portable")
    with zipfile.ZipFile(root / binary[2]) as core:
        def read_metadata(name):
            if core.getinfo(name).file_size > MAX_METADATA:
                raise ValueError("Oversized Browser descriptor")
            return json.loads(core.read(name).decode("utf-8-sig"), object_pairs_hook=unique_object)
        component = read_metadata("BROWSER_COMPONENT.json")
        portable_build = read_metadata("BUILD_PROVENANCE.json")
    proof = build.get("browserRuntime", {})
    if (not isinstance(proof, dict) or not HEX.fullmatch(str(proof.get("manifestSha256", "")))
            or portable_build != build or build.get("browserRuntimeDelivery") != "EXTERNAL_COMPONENT_REQUIRED"
            or proof.get("sourceCommit") != sha or proof.get("sdkSha256") != BROWSER_SDK
            or component != {
                "schema": "arsonmix.windows-browser-split.v1",
                "sourceCommit": sha, "name": binary[3],
                "bytes": (root / binary[3]).stat().st_size, "sha256": hashes[binary[3]],
                "sdkSha256": BROWSER_SDK, "runtimeManifestSha256": proof.get("manifestSha256"),
            }
            or installer.get("browserRuntimeInstall") != "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE"
            or installer.get("browserRuntimeManifestSha256") != proof.get("manifestSha256")):
        raise ValueError("Browser delivery differs between Setup, Portable and runtime")
    browser_name = "BrowserRuntime/CEF_RUNTIME_PROVENANCE.json"
    rows = {r["path"]: r["sha256"] for r in zip_inventory(root / binary[3])}
    if rows.pop(browser_name, None) != proof.get("manifestSha256"):
        raise ValueError("Detached runtime manifest digest mismatch")
    with zipfile.ZipFile(root / binary[3]) as z:
        if z.getinfo(browser_name).file_size > MAX_METADATA:
            raise ValueError("Oversized Browser runtime manifest")
        info = json.loads(z.read(browser_name).decode("utf-8-sig"), object_pairs_hook=unique_object)
    if (info.get("sourceCommit") != sha or info.get("sdkSha256") != BROWSER_SDK
            or not isinstance(info.get("files"), dict)
            or rows != {"BrowserRuntime/" + name: digest for name, digest in info["files"].items()}):
        raise ValueError("Detached Browser payload differs from its qualified inventory")


def calculate(root, platform, tag, sha, existing=False):
    if not SHA.fullmatch(sha) or not (TAG.fullmatch(tag) or
                                      (platform == "windows" and tag in WINDOWS_BETAS) or
                                      (platform in ("linux","macos") and NATIVE_PORT_SOURCES.get(tag) == sha)):
        raise ValueError("Invalid release identity")
    root = Path(root)
    binary, metadata, sums = layout(platform, tag)
    manifest = f"RELEASE_TRUST-{platform}.json"
    expected = set(binary + metadata + [sums])
    if existing:
        expected.add(manifest)
    entries = list(root.iterdir())
    if {p.name for p in entries} != expected or any(
            not p.is_file() or p.is_symlink() or p.stat().st_size == 0 for p in entries):
        raise ValueError("Unexpected, missing, empty or non-regular release asset")
    rows = [{"name": name, "bytes": (root / name).stat().st_size,
             "sha256": file_hash(root / name)} for name in sorted(expected - {manifest})]
    hashes = {r["name"]: r["sha256"] for r in rows}
    declared = {}
    if (root / sums).stat().st_size > MAX_METADATA:
        raise ValueError("Checksum file too large")
    for line in (root / sums).read_text(encoding="utf-8-sig").splitlines():
        match = re.fullmatch(r"([0-9a-fA-F]{64})  ([A-Za-z0-9._-]+)", line)
        if not match or match[2] in declared:
            raise ValueError("Malformed or duplicate checksum entry")
        declared[match[2]] = match[1].lower()
    if declared != {name: hashes[name] for name in binary}:
        raise ValueError("Binary checksum mismatch")
    if platform == "windows":
        build, installer = [json_file(root / n) for n in metadata[:2]]
        if build.get("sourceCommit") != sha or installer.get("sourceCommit") != sha:
            raise ValueError("Windows source provenance mismatch")
        if installer.get("installerSha256") != hashes[binary[0]]:
            raise ValueError("Installer provenance mismatch")
        if tag in BROWSER_SETUP_BETAS:
            portable = []
            proof = build.get("browserRuntime", {})
            fx = build.get("nativeFxInventory", {})
            if (root / binary[0]).stat().st_size > UPDATE_LIMIT:
                raise ValueError(f"Browser Setup exceeds updater limit: {(root / binary[0]).stat().st_size} > {UPDATE_LIMIT} bytes")
            if (json_file(root / M9_SOURCE) != m9_source_inventory(sha, tag)
                    or build.get("mixerPresentation") != "WEBVIEW_DESKTOP_PRIMARY"
                    or build.get("webViewStartupSmoke") != "EXACT_PACKAGED_EXE_GUI_READY_NO_AUDIO"
                    or build.get("fatStatus") != "SOFTWARE_VERIFIED_PREVIEW_CANDIDATE"
                    or not HEX.fullmatch(str(build.get("exeSha256", "")))
                    or not isinstance(fx, dict)
                    or fx.get("mixerPresentation") != "WEBVIEW_DESKTOP_PROFILE"
                    or fx.get("exeSha256") != build.get("exeSha256")
                    or fx.get("launchVerified") is not True
                    or fx.get("nativeFx") != list(BROWSER_SETUP_WEBVIEW_FX)
                    or build.get("browserRuntimeDelivery") != "VERIFIED"
                    or not isinstance(proof, dict)
                    or proof.get("sourceCommit") != sha
                    or proof.get("sdkSha256") != BROWSER_SDK
                    or not HEX.fullmatch(str(proof.get("manifestSha256", "")))
                    or installer.get("appVersion") != tag[1:]
                    or installer.get("guiSha256") != build.get("exeSha256")
                    or installer.get("updaterTest") != "WM_CLOSE_IN_PLACE_SHA256_AND_USER_DATA_PRESERVED"
                    or installer.get("vbCablePayload") != "OFFICIAL_STANDARD_ARCHIVE_VERIFIED_FRESH_AND_UPGRADE_NO_DRIVER_EXECUTION_IN_SILENT_TEST"
                    or installer.get("browserRuntimeInstall") != "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE"
                    or installer.get("browserRuntimeManifestSha256") != proof.get("manifestSha256")):
                raise ValueError("Browser Setup provenance or installed payload mismatch")
        else:
            with zipfile.ZipFile(root / binary[1]) as z:
                if z.namelist() != [binary[0]]:
                    raise ValueError("Setup ZIP content mismatch")
                info = z.getinfo(binary[0])
                if (stat.S_ISLNK(info.external_attr >> 16) or
                        info.file_size != (root / binary[0]).stat().st_size):
                    raise ValueError("Setup ZIP installer size/type mismatch")
                with z.open(info) as f:
                    if digest(f) != hashes[binary[0]]:
                        raise ValueError("Setup ZIP installer mismatch")
            portable = zip_inventory(root / binary[2])
            if tag in WINDOWS_BETAS:
                if installer.get("appVersion") != tag[1:]:
                    raise ValueError("Windows installer version does not match official Beta tag")
                if json_file(root / M9_SOURCE) != m9_source_inventory(sha, tag):
                    raise ValueError("M9 corresponding source does not match the exact reviewed inputs")
                if not any(r["path"] == M9_SOURCE and r["sha256"] == hashes[M9_SOURCE]
                           for r in portable):
                    raise ValueError("M9 corresponding source is missing or different inside Portable")
            if tag in (WEBVIEW_BETA, BROWSER_BETA):
                evidence = build.get("nativeFxInventory")
                if (build.get("mixerPresentation") != "WEBVIEW_DESKTOP_PRIMARY"
                        or build.get("webViewStartupSmoke") != "EXACT_PACKAGED_EXE_GUI_READY_NO_AUDIO"
                        or build.get("fatStatus") != "SOFTWARE_VERIFIED_PREVIEW_CANDIDATE"
                        or (tag == WEBVIEW_BETA and build.get("ownerAcceptedRuntimeBaseline") != WEBVIEW_PHYSICAL_BASELINE)
                        or not isinstance(evidence, dict)
                        or evidence.get("mixerPresentation") != "WEBVIEW_DESKTOP_PROFILE"
                        or evidence.get("exeSha256") != build.get("exeSha256")
                        or evidence.get("launchVerified") is not True
                        or evidence.get("nativeFx") != list(BROWSER_WEBVIEW_FX if tag == BROWSER_BETA else WEBVIEW_FX)):
                    raise ValueError("Windows WebView full-FX evidence mismatch")
                with zipfile.ZipFile(root / binary[2]) as z:
                    try:
                        info = z.getinfo(WEBVIEW_INVENTORY)
                    except KeyError as err:
                        raise ValueError("WebView inventory missing from Portable") from err
                    if (info.file_size > MAX_METADATA or evidence != json.loads(
                            z.read(info).decode("utf-8-sig"), object_pairs_hook=unique_object)):
                        raise ValueError("WebView inventory differs inside Portable")
            if tag == BROWSER_BETA:
                browser_assets(root, binary, hashes, build, installer, portable, sha)
            exe = build.get("executable")
            if not isinstance(exe, str) or not any(
                    r["path"] == exe and r["sha256"] == build.get("exeSha256") for r in portable):
                raise ValueError("Portable executable provenance mismatch")
            if installer.get("guiSha256") != build.get("exeSha256"):
                raise ValueError("Installer and portable GUI mismatch")
    else:
        provenance = json_file(root / metadata[0])
        if (provenance.get("sourceCommit") != sha or provenance.get("tag") != tag
                or provenance.get("platform") != platform or provenance.get("asset") != binary[0]
                or provenance.get("assetSha256") != hashes[binary[0]]):
            raise ValueError("OS package provenance mismatch")
        if tag in NATIVE_PORT_SOURCES and (provenance.get("qualificationOnly") is not False or
                provenance.get("releaseProfile") != "native-platform-preview" or
                provenance.get("applicationVersion") != "0.5.0-dev+g"+sha[:8] or
                provenance.get("browserWorkspace") is not False):
            raise ValueError("Native preview identity/profile mismatch")
        if platform == "macos" and tag in NATIVE_PORT_SOURCES and provenance.get("minimumMacOSDeploymentTarget") != "13.3":
            raise ValueError("Native preview macOS deployment target mismatch")
        portable = []
    return {"schema": "arsonmix.release-trust.v1", "repository": "masarray/arsonmix",
            "sourceCommit": sha, "tag": tag, "platform": platform,
            "assets": rows, "portableFileInventory": portable,
            "inventoryScope": ("native OS package and provenance; not a transitive dependency SBOM" if platform != "windows" and tag in NATIVE_PORT_SOURCES else
                               "installer-only; no Portable published" if tag in BROWSER_SETUP_BETAS
                               else "actual Windows portable ZIP files only; not a transitive dependency SBOM")}

def verify_uploaded_draft(root, release, tag, sha):
    if (release.get("tag_name") != tag or release.get("target_commitish") != sha
            or release.get("draft") is not True
            or (tag in WINDOWS_BETAS and release.get("prerelease") is not True)):
        raise ValueError("Draft release identity mismatch")
    assets = release.get("assets")
    if not isinstance(assets, list) or len(assets) != len(list(root.iterdir())):
        raise ValueError("Draft asset count mismatch")
    expected = {p.name: p for p in root.iterdir()}
    for asset in assets:
        path = expected.pop(asset.get("name"), None)
        if (path is None or asset.get("state") != "uploaded"
                or asset.get("size") != path.stat().st_size
                or asset.get("digest") != "sha256:" + file_hash(path)):
            raise ValueError("Draft uploaded asset digest mismatch")
    if expected:
        raise ValueError("Draft missing assets")

def verify_github_draft(root, tag, sha):
    # Query the authenticated list, because the public tag endpoint need not
    # resolve unpublished drafts. No response or credential is logged.
    result = subprocess.run(["gh", "api", "--paginate", "--slurp",
                             "repos/masarray/arsonmix/releases?per_page=100"],
                            check=True, capture_output=True, text=True, timeout=120)
    matches = [r for page in json.loads(result.stdout) for r in page if r.get("tag_name") == tag]
    if len(matches) != 1:
        raise ValueError("Expected exactly one release draft")
    verify_uploaded_draft(root, matches[0], tag, sha)

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["create", "verify", "verify-upload", "create-m9-source"])
    parser.add_argument("--directory", required=True, type=Path)
    parser.add_argument("--platform", required=True, choices=["windows", "linux", "macos"])
    parser.add_argument("--tag", required=True)
    parser.add_argument("--sha", required=True)
    args = parser.parse_args()
    if args.mode == "create-m9-source":
        if args.platform != "windows" or args.tag not in WINDOWS_BETAS:
            raise ValueError("Source inventory command is for reviewed Windows betas only")
        with (args.directory / M9_SOURCE).open("x", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(m9_source_inventory(args.sha, args.tag), indent=2, sort_keys=True) + "\n")
        print("M9_CORRESPONDING_SOURCE_WRITTEN", args.sha)
        return
    path = args.directory / f"RELEASE_TRUST-{args.platform}.json"
    data = calculate(args.directory, args.platform, args.tag, args.sha, args.mode != "create")
    if args.mode == "create":
        with path.open("x", encoding="utf-8", newline="\n") as f:
            f.write(json.dumps(data, indent=2, sort_keys=True) + "\n")
    elif json_file(path) != data:
        raise ValueError("Release trust manifest mismatch")
    if args.mode == "verify-upload":
        if args.platform != "windows":
            raise ValueError("Draft verification is Windows publication only")
        verify_github_draft(args.directory, args.tag, args.sha)
    print("RELEASE_TRUST_" + args.mode.upper() + "_PASS", args.platform, len(data["assets"]))

if __name__ == "__main__":
    main()
