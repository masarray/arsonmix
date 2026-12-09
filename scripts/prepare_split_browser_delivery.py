# SPDX-License-Identifier: AGPL-3.0-only
"""Build a measured, hash-bound core/CEF candidate; never publish it."""
import argparse
import json
from pathlib import Path
import tempfile
import zipfile

from release_trust_manifest import HEX, SHA, file_hash, json_file, zip_inventory
from verify_browser_runtime_tree import RUNTIME_MANIFEST, SDK, verify

UPDATER_LIMIT = 200 * 1024**2
SHAPE = "arsonmix.windows-browser-split.v1"


def write_json(value):
    return (json.dumps(value, indent=2, sort_keys=True, ensure_ascii=True) + "\n").encode()


def add_file(archive, path, name):
    # Stable ZIP headers: file timestamps and machine permissions do not name
    # a different component when source bytes did not change.
    info = zipfile.ZipInfo(name)
    info.compress_type = zipfile.ZIP_DEFLATED
    info.create_system = 0
    info.external_attr = 0o644 << 16
    info._compresslevel = 3
    with archive.open(info, "w") as out, path.open("rb") as inp:
        while chunk := inp.read(1024 * 1024):
            out.write(chunk)


def prepare(source, sha, output, *, tag=None):
    if tag not in (None, "v0.5.0-beta.3"):
        raise ValueError("Invalid Browser release packaging tag")
    source, output = Path(source).resolve(), Path(output).resolve()
    if (source == output or source in output.parents or output.exists() or
            not SHA.fullmatch(sha)):
        raise ValueError("Output must be a new directory outside the verified source tree")
    runtime_count = verify(source, sha)
    if not runtime_count:
        raise ValueError("Verified Browser-enabled source image required")
    build = json_file(source / "BUILD_PROVENANCE.json")
    exe = build.get("executable", "")
    if (not isinstance(exe, str) or not exe.endswith(".exe") or "/" in exe or "\\" in exe
            or not isinstance(build.get("exeSha256"), str) or not HEX.fullmatch(build["exeSha256"])
            or file_hash(source / exe) != build["exeSha256"]):
        raise ValueError("Windows mixer executable does not match its source receipt")
    if build.get("mixerPresentation") != "WEBVIEW_DESKTOP_PRIMARY":
        raise ValueError("Only the existing approved WebView profile is eligible")
    files = {}
    for path in source.rglob("*"):
        if path.is_symlink() or getattr(path, "is_junction", lambda: False)():
            raise ValueError("Unexpected distribution link")
        if path.is_file():
            files[path.relative_to(source).as_posix()] = path
    if "BROWSER_COMPONENT.json" in files:
        raise ValueError("Input image is already split")
    output.parent.mkdir(parents=True, exist_ok=True)
    # A failed or interrupted run must not leave an apparently valid candidate
    # directory; the final same-volume rename is the publication boundary.
    with tempfile.TemporaryDirectory(prefix=".browser-split-", dir=output.parent) as stage:
        dest = Path(stage) / "candidate"
        dest.mkdir()
        core = dest / (f"ArSonMix-{tag}-Windows-x64-Portable.zip" if tag else "ArSonMix-Windows-x64-Core-Candidate.zip")
        browser = dest / (f"ArSonMix-{tag}-Windows-x64-BrowserRuntime.zip" if tag else
                          "ArSonMix-Windows-x64-BrowserRuntime-Candidate.zip")
        with zipfile.ZipFile(browser, "w", allowZip64=True) as archive:
            for name, path in sorted(files.items()):
                if name.startswith("BrowserRuntime/"):
                    add_file(archive, path, name)
        component = {
            "schema": SHAPE,
            "sourceCommit": sha,
            "name": browser.name,
            "bytes": browser.stat().st_size,
            "sha256": file_hash(browser),
            "sdkSha256": SDK,
            "runtimeManifestSha256": build["browserRuntime"]["manifestSha256"],
        }
        build["browserRuntimeDelivery"] = "EXTERNAL_COMPONENT_REQUIRED"
        with zipfile.ZipFile(core, "w", allowZip64=True, compression=zipfile.ZIP_DEFLATED) as archive:
            for name, path in sorted(files.items()):
                if name != "BUILD_PROVENANCE.json" and not name.startswith("BrowserRuntime/"):
                    add_file(archive, path, name)
            archive.writestr("BUILD_PROVENANCE.json", write_json(build))
            archive.writestr("BROWSER_COMPONENT.json", write_json(component))
        if max(core.stat().st_size, component["bytes"]) > UPDATER_LIMIT:
            raise ValueError("Windows candidate exceeds the 200 MiB per-download ceiling")
        core_rows = {row["path"]: row["sha256"] for row in zip_inventory(core)}
        browser_rows = {row["path"]: row["sha256"] for row in zip_inventory(browser)}
        for name, path in files.items():
            if name == "BUILD_PROVENANCE.json":
                continue
            actual = browser_rows if name.startswith("BrowserRuntime/") else core_rows
            if actual.get(name) != file_hash(path):
                raise ValueError(f"Split candidate changed distribution bytes: {name}")
        if len(browser_rows) != runtime_count + 1 or browser_rows.get(
                "BrowserRuntime/" + RUNTIME_MANIFEST) != component["runtimeManifestSha256"]:
            raise ValueError("CEF archive does not match the verified runtime inventory")
        summary = {
            "schema": SHAPE,
            "sourceCommit": sha,
            "status": "PACKAGING_CANDIDATE_NOT_PUBLIC",
            "core": {"name": core.name, "bytes": core.stat().st_size, "sha256": file_hash(core)},
            "browser": component,
            "runtimeFiles": runtime_count,
        }
        (dest / "SPLIT_DELIVERY_RECEIPT.json").write_bytes(write_json(summary))
        dest.rename(output)
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--image", type=Path, required=True)
    parser.add_argument("--sha", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--tag")
    args = parser.parse_args()
    try:
        print(write_json(prepare(args.image, args.sha, args.output, tag=args.tag)).decode(), end="")
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        raise SystemExit(str(exc)) from exc
