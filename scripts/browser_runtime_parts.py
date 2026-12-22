# SPDX-License-Identifier: AGPL-3.0-only
"""Package reusable CEF and reconstruct a verified, fresh BrowserRuntime. Never executes payloads."""
import argparse
import hashlib
import json
import shutil
import stat
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

from prepare_split_browser_delivery import add_file, write_json
from release_trust_manifest import HEX, SHA, file_hash, json_file, safe_member_part
from verify_browser_runtime_tree import RUNTIME_MANIFEST, SDK, verify

BRIDGE = {"ArSonBrowser.dll", "AD-FILTER-NOTICES.txt", "AD-FILTER-SOURCES.zip", RUNTIME_MANIFEST}
LIMIT = 1024**3
PREFIX = "BrowserRuntime/"


def package(image, source, output):
    image, output = Path(image).resolve(), Path(output).resolve()
    if output == image or image in output.parents or output.exists():
        raise ValueError("Select a new output outside the staged image")
    if not verify(image, source):
        raise ValueError("Verified full BrowserRuntime required")
    runtime = image / "BrowserRuntime"
    manifest = json_file(runtime / RUNTIME_MANIFEST)
    files = set(manifest["files"]) | {RUNTIME_MANIFEST}
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as temp:
        folder = Path(temp) / "parts"
        folder.mkdir()
        specs = (
            ("cef", f"ArSonMix-CEF-{SDK[:12]}-Windows-x64.zip", files - BRIDGE),
            ("bridge", f"ArSonMix-BrowserBridge-{source[:12]}-Windows-x64.zip", files & BRIDGE),
        )
        receipt = {"sourceCommit": source, "sdkSha256": SDK,
                   "runtimeManifestSha256": file_hash(runtime / RUNTIME_MANIFEST)}
        for kind, name, members in specs:
            path = folder / name
            with zipfile.ZipFile(path, "w") as archive:
                for member in sorted(members):
                    add_file(archive, runtime / member, PREFIX + member)
            receipt[kind] = {"name": name, "bytes": path.stat().st_size, "sha256": file_hash(path)}
        # Exercise the same verifier/assembler the recipient uses before admitting packages.
        assemble(folder / receipt["cef"]["name"], folder / receipt["bridge"]["name"],
                 Path(temp) / "verified", source, receipt["runtimeManifestSha256"])
        (folder / "BROWSER_PARTS_RECEIPT.json").write_bytes(write_json(receipt))
        folder.rename(output)
    return receipt


def members(archive, bridge):
    result = {}
    seen = set()
    entries = archive.infolist()
    if len(entries) > 801 or sum(i.file_size for i in entries) > LIMIT:
        raise ValueError("Excessive runtime archive")
    for item in entries:
        name = item.orig_filename
        if not name.startswith(PREFIX):
            raise ValueError("Unexpected ZIP root")
        name = name[len(PREFIX):]
        path = PurePosixPath(name)
        mode = stat.S_IFMT(item.external_attr >> 16)
        if (not path.parts or name != path.as_posix() or path.is_absolute() or "\\" in name
                or not all(safe_member_part(part) for part in path.parts)
                or name.casefold() in seen or item.is_dir() or mode not in (0, stat.S_IFREG)
                or (name in BRIDGE) != bridge):
            raise ValueError("Invalid runtime ZIP member: " + repr(name))
        seen.add(name.casefold())
        result[name] = item
    return result


def assemble(cef, bridge, output, source, expected_manifest_hash):
    if not SHA.fullmatch(source) or not HEX.fullmatch(expected_manifest_hash):
        raise ValueError("Expected exact source and trusted runtime manifest SHA-256 required")
    output = Path(output)
    if output.exists() or output.is_symlink():
        raise ValueError("Select a fresh BrowserRuntime destination, not an existing folder")
    with zipfile.ZipFile(cef) as base, zipfile.ZipFile(bridge) as patch:
        base_members, patch_members = members(base, False), members(patch, True)
        info = patch_members.get(RUNTIME_MANIFEST)
        if info is None or info.file_size > 256 * 1024:
            raise ValueError("Missing or excessive bridge manifest")
        proof_bytes = patch.read(info)
        if hashlib.sha256(proof_bytes).hexdigest() != expected_manifest_hash:
            raise ValueError("Bridge does not match the trusted runtime manifest")
        proof = json.loads(proof_bytes)
        inventory = proof.get("files")
        if not isinstance(inventory, dict) or (proof.get("sdkSha256"), proof.get("sourceCommit")) != (SDK, source):
            raise ValueError("Wrong SDK or source binding")
        if (base_members.keys() != inventory.keys() - BRIDGE
                or patch_members.keys() != ((inventory.keys() & BRIDGE) | {RUNTIME_MANIFEST})):
            raise ValueError("Runtime parts are missing, overlap, or contain extra members")
        with tempfile.TemporaryDirectory(prefix=".browser-runtime-", dir=output.parent) as temp:
            stage = Path(temp)
            runtime = stage / "BrowserRuntime"
            runtime.mkdir()
            for archive, entries in ((base, base_members), (patch, patch_members)):
                for name, item in entries.items():
                    path = runtime / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(item) as src, path.open("xb") as dst:
                        shutil.copyfileobj(src, dst, 1024 * 1024)
            (stage / "BUILD_PROVENANCE.json").write_bytes(write_json({
                "sourceCommit": source, "browserRuntimeDelivery": "VERIFIED",
                "browserRuntime": {"sourceCommit": source, "sdkSha256": SDK,
                                   "manifestSha256": expected_manifest_hash},
            }))
            verify(stage, source)
            if output.exists() or output.is_symlink():
                raise ValueError("Destination appeared during verification")
            runtime.rename(output)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    for command, options in (("package", ("image", "output", "source")),
                             ("assemble", ("cef", "bridge", "output", "source", "manifest-sha"))):
        sub = commands.add_parser(command)
        for option in options:
            sub.add_argument("--" + option, required=True,
                             type=str if option in ("source", "manifest-sha") else Path)
    args = parser.parse_args()
    try:
        if args.command == "package":
            print(write_json(package(args.image, args.source, args.output)).decode(), end="")
        else:
            assemble(args.cef, args.bridge, args.output, args.source, args.manifest_sha)
            print("BROWSER_RUNTIME_PARTS_VERIFIED", args.source)
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        raise SystemExit(str(exc)) from exc
