# SPDX-License-Identifier: AGPL-3.0-only
"""Verify the optional bundled Browser before and after Windows installation."""
import argparse
import hashlib
import re
from pathlib import Path, PurePosixPath

from release_trust_manifest import HEX, SHA, json_file, safe_member_part
from brave_source_archive import verify_archive

# Historical WebView and Beta.7–11 custody remains pinned to its original SDK.
SDK = "fe7827c942d14b1871d21b25cc787650bfa8eb4c3f4b4f9e50a5c8b66642936e"
# Newly built native BrowserRuntime uses the qualified 156.0.8078.149 security patch.
NATIVE_SDK = "4220c0606d745d0b1e2f0e268dedb98843137e22466efde4e190094d9ea89699"
RUNTIME_MANIFEST = "CEF_RUNTIME_PROVENANCE.json"
REQUIRED = {"ArSonBrowser.exe", "ArSonBrowser.dll", "libcef.dll", "icudtl.dat",
            "resources.pak", "CEF-LICENSE.txt"}
RECEIPT = ("pass", "actualCefFrame", "pointerInput", "pcmCaptured", "resize",
           "hideShowSameProcess", "cleanExit", "jobLimits", "heartbeatStall",
           "forcedTreeExit", "micContinued", "sameProfileRestart",
           "zoomReadbackReset", "hiddenPcmContinued", "closeMicContinued",
           "closeTreeAndWorkerReaped")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def regular(path):
    return path.is_file() and not path.is_symlink()


def verify(root, expected, reference=None, *, native_sdk=False):
    expected_sdk = NATIVE_SDK if native_sdk else SDK
    root = Path(root)
    runtime = root / "BrowserRuntime"
    build_path = root / "BUILD_PROVENANCE.json"
    if not regular(build_path):
        raise ValueError("Missing exact-source build provenance")
    build = json_file(build_path)
    if not SHA.fullmatch(expected) or build.get("sourceCommit") != expected:
        raise ValueError("Browser installation source mismatch")
    if reference is not None and digest(build_path) != digest(Path(reference)):
        raise ValueError("Installed build provenance differs from the verified Portable")
    if "browserRuntimeDelivery" not in build:
        if runtime.exists() or runtime.is_symlink():
            raise ValueError("Undeclared BrowserRuntime directory")
        return 0
    if build["browserRuntimeDelivery"] != "VERIFIED" or not runtime.is_dir() or runtime.is_symlink():
        raise ValueError("Browser runtime staging is incomplete")
    proof = build.get("browserRuntime")
    manifest_path = runtime / RUNTIME_MANIFEST
    if (not isinstance(proof, dict) or proof.get("sourceCommit") != expected
            or proof.get("sdkSha256") != expected_sdk or not regular(manifest_path)
            or digest(manifest_path) != proof.get("manifestSha256")):
        raise ValueError("Browser runtime manifest or SDK hash mismatch")
    manifest = json_file(manifest_path)
    receipt = manifest.get("workspaceReceipt")
    if (manifest.get("sourceCommit") != expected or manifest.get("sdkSha256") != expected_sdk
            or not isinstance(receipt, dict) or any(receipt.get(k) is not True for k in RECEIPT)):
        raise ValueError("Missing exact-source Browser workspace evidence")
    files = manifest.get("files")
    if (not isinstance(files, dict) or not REQUIRED <= files.keys() or len(files) > 800
            or not any(re.fullmatch(r"locales/[^/]+[.]pak", name) for name in files)):
        raise ValueError("Incomplete or excessive Browser runtime inventory")
    seen = set()
    for name, sha in files.items():
        path = PurePosixPath(name)
        if ("\\" in name or path.is_absolute() or path.as_posix() != name or not path.parts
                or not all(safe_member_part(p) for p in path.parts)
                or name.casefold() == RUNTIME_MANIFEST.casefold()
                or name.casefold() in seen
                or not isinstance(sha, str) or not HEX.fullmatch(sha)):
            raise ValueError("Invalid Browser runtime inventory path or digest")
        seen.add(name.casefold())
    actual = set()
    for path in runtime.rglob("*"):
        if path.is_symlink() or getattr(path, "is_junction", lambda: False)():
            raise ValueError("Unexpected Browser runtime link")
        if path.is_dir():
            continue
        name = path.relative_to(runtime).as_posix()
        if name == RUNTIME_MANIFEST:
            continue
        if not regular(path) or name not in files or digest(path) != files[name]:
            raise ValueError(f"Browser runtime payload mismatch: {name}")
        actual.add(name)
    if actual != files.keys():
        raise ValueError("Browser runtime payload missing")
    brave = manifest.get("braveProfile")
    archive_name = "AD-FILTER-SOURCES.zip"
    if brave is not None or archive_name in files or receipt.get("adFilterBraveStandardProfile"):
        if (not isinstance(brave, dict) or archive_name not in files
                or "AD-FILTER-NOTICES.txt" not in files
                or receipt.get("adFilterBraveStandardProfile") is not True
                or receipt.get("adFilterTogglePreservedPcm") is not True
                or brave.get("sourceArchiveSha256") != files[archive_name]
                or verify_archive(runtime / archive_name, brave.get("profileSha256")) != brave):
            raise ValueError("Brave Standard packaged-source evidence mismatch")
    return len(actual)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, required=True)
    parser.add_argument("--sha", required=True)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--native-sdk", action="store_true", help="Require the current native security-patched SDK")
    args = parser.parse_args()
    try:
        count = verify(args.root, args.sha, args.reference, native_sdk=args.native_sdk)
    except (OSError, ValueError) as exc:
        raise SystemExit(str(exc)) from exc
    print(f"BROWSER_RUNTIME_TREE_VERIFIED assets={count} sha={args.sha}")
