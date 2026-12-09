# SPDX-License-Identifier: AGPL-3.0-only
"""Release preflight for a detached Windows Browser component.

The caller must obtain the expected identity from a verified release, never
from the Browser ZIP or its adjacent JSON. This helper does not download,
launch, or install a runtime into a live mixer.
"""
import argparse
import json
from pathlib import Path
import shutil
import tempfile
import zipfile

from prepare_split_browser_delivery import SHAPE, UPDATER_LIMIT
from release_trust_manifest import HEX, SHA, file_hash, zip_inventory
from verify_browser_runtime_tree import RUNTIME_MANIFEST, SDK, verify

PREFIX = "BrowserRuntime/"
MAX_RUNTIME_BYTES = 1024**3
MAX_RUNTIME_FILES = 801


def stage(archive, destination, *, source, digest, size, manifest_digest):
    archive, destination = Path(archive), Path(destination)
    if (not SHA.fullmatch(source) or not HEX.fullmatch(digest)
            or not HEX.fullmatch(manifest_digest) or not 0 < size <= UPDATER_LIMIT):
        raise ValueError("Invalid trusted Browser component identity")
    if (not destination.parent.is_dir() or destination.exists()
            or destination.is_symlink()):
        raise ValueError("Browser staging destination must be new, in an existing parent")
    with tempfile.TemporaryDirectory(prefix=".browser-admission-", dir=destination.parent) as temp:
        root = Path(temp)
        snapshot = root / "component.zip"
        # Verify the same private bytes that will be opened for extraction.
        # Stop at size+1 instead of copying an unbounded/untrusted input.
        with archive.open("rb") as src, snapshot.open("xb") as dst:
            actual = 0
            while chunk := src.read(min(1024**2, size + 1 - actual)):
                actual += len(chunk)
                if actual > size:
                    raise ValueError("Browser component size mismatch")
                dst.write(chunk)
        if actual != size or file_hash(snapshot) != digest:
            raise ValueError("Browser component size or SHA-256 mismatch")
        with zipfile.ZipFile(snapshot) as z:
            members = z.infolist()
            if (not members or len(members) > MAX_RUNTIME_FILES
                    or sum(m.file_size for m in members) > MAX_RUNTIME_BYTES
                    or any(m.is_dir() or not m.filename.startswith(PREFIX) for m in members)):
                raise ValueError("Unexpected Browser component members")
            # Shared release verifier rejects aliases, links, collisions and
            # file/parent ambiguity, across Windows and Linux.
            rows = {row["path"]: row for row in zip_inventory(snapshot)}
            expected_manifest = rows.get(PREFIX + RUNTIME_MANIFEST, {})
            if expected_manifest.get("sha256") != manifest_digest:
                raise ValueError("Browser runtime manifest hash mismatch")
            candidate = root / "candidate"
            for name in rows:
                target = candidate.joinpath(*name.split("/"))
                target.parent.mkdir(parents=True, exist_ok=True)
                with z.open(name) as src, target.open("xb") as dst:
                    shutil.copyfileobj(src, dst, 1024**2)
        provenance = candidate / "BUILD_PROVENANCE.json"
        provenance.write_text(json.dumps({
            "sourceCommit": source, "browserRuntimeDelivery": "VERIFIED",
            "browserRuntime": {"sourceCommit": source, "sdkSha256": SDK,
                               "manifestSha256": manifest_digest},
        }), encoding="utf-8")
        count = verify(candidate, source)
        receipt = {"schema": SHAPE, "sha256": digest, "sourceCommit": source,
                   "runtimeManifestSha256": manifest_digest, "runtimeFiles": count}
        # Recheck: never clobber an installed or previously approved runtime.
        if destination.exists() or destination.is_symlink():
            raise ValueError("Browser staging destination is no longer new")
        (candidate / "COMPONENT_ADMISSION.json").write_text(json.dumps(receipt), encoding="utf-8")
        candidate.rename(destination)
        return receipt


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--destination", type=Path, required=True)
    parser.add_argument("--source", required=True)
    parser.add_argument("--sha256", required=True)
    parser.add_argument("--bytes", type=int, required=True)
    parser.add_argument("--manifest-sha256", required=True)
    args = parser.parse_args()
    try:
        print(json.dumps(stage(args.archive, args.destination, source=args.source,
                               digest=args.sha256, size=args.bytes,
                               manifest_digest=args.manifest_sha256)))
    except (OSError, ValueError, zipfile.BadZipFile) as exc:
        raise SystemExit(str(exc)) from exc
