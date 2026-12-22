#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Stage evidence from a fresh, official Brave component cache. Not for distribution."""
import argparse
import hashlib
import json
from pathlib import Path
import re

from prepare_brave_catalog import CATALOG_REV, MAX_CATALOG, prepare
from verify_document_profile import MAX_LIST_BYTES, MAX_RESOURCE_BYTES, MAX_TOTAL_LIST_BYTES
from stage_packaged_brave_profile import RESOURCE_ID

CATALOG_BLOB = "0e48eab2231d71acd317debedff2e0b1285dad16"
VERSION = re.compile(r"[0-9]{1,8}(?:\.[0-9]{1,8}){1,3}")


def capture(profile, catalog, output):
    with catalog.open("rb") as handle:
        blob = handle.read(MAX_CATALOG + 1)
    if len(blob) > MAX_CATALOG:
        raise ValueError("oversized catalog")
    # Compare against the Git object read from the pinned revision, not a hash
    # taken from the same network download's response metadata.
    if hashlib.sha1(f"blob {len(blob)}\0".encode() + blob).hexdigest() != CATALOG_BLOB:
        raise ValueError("pinned catalog Git object mismatch")
    catalog_pin = hashlib.sha256(blob).hexdigest()
    components = prepare(blob, catalog_pin)["components"]
    entries, inputs = [], []
    total = 0
    for item in [*components, {"upstream_component": RESOURCE_ID}]:
        cid = item["upstream_component"]
        if not re.fullmatch(r"[a-p]{32}", cid):
            raise ValueError("invalid component id")
        filename, limit = ("resources.json", MAX_RESOURCE_BYTES) if cid == RESOURCE_ID else ("list.txt", MAX_LIST_BYTES)
        folder = profile / cid
        if not folder.is_dir() or folder.is_symlink():
            raise FileNotFoundError(f"waiting for component {cid}")
        versions = sorted(
            (p for p in folder.iterdir() if VERSION.fullmatch(p.name)
             and p.is_dir() and not p.is_symlink()),
            key=lambda p: tuple(int(i) for i in p.name.split(".")), reverse=True,
        )
        if not versions or not (versions[0] / filename).is_file():
            raise FileNotFoundError(f"waiting for payload {cid}")
        item_path = versions[0] / filename
        if item_path.is_symlink():
            raise ValueError("symbolic link in component payload")
        size = item_path.stat().st_size
        if size == 0:
            raise FileNotFoundError(f"waiting for nonempty payload {cid}")
        if size > limit:
            raise ValueError(f"component {cid}: {size} bytes exceeds {limit}")
        with item_path.open("rb") as file:
            data = file.read(limit + 1)
        if not 0 < len(data) <= limit:
            raise ValueError(f"invalid size for {cid}")
        if cid != RESOURCE_ID:
            total += len(data)
        name = f"{cid}-{filename}"
        receipt = {"file": name, "sha256": hashlib.sha256(data).hexdigest()}
        inputs.append((name, data, versions[0].name))
        if cid == RESOURCE_ID:
            resources = receipt
        else:
            entries.append({**receipt, "permission_mask": item["upstream_permission_mask"],
                            "upstream_component": cid,
                            "upstream_first_party": item["upstream_first_party"]})
    if total > MAX_TOTAL_LIST_BYTES:
        raise ValueError("combined lists exceed compiler limit")
    output.mkdir()
    for name, data, version in inputs:
        (output / name).write_bytes(data)
        print(f"{name} {version} {hashlib.sha256(data).hexdigest()} {len(data)} bytes")
    manifest = {
        "schema": 2, "resources": resources, "lists": entries,
        "provenance": {"catalog_revision": CATALOG_REV, "catalog_sha256": catalog_pin,
                       "acquisition": "official-brave-isolated-profile",
                       "component_versions": {name: version for name, _, version in inputs},
                       "production_authorized": False},
    }
    (output / "profile.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("profile", "catalog", "output"):
        p.add_argument(name, type=Path)
    args = p.parse_args()
    try:
        capture(args.profile, args.catalog, args.output)
    except FileNotFoundError as exc:
        print(exc)
        raise SystemExit(75)
