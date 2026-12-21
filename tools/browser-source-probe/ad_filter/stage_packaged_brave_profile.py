#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Stage an offline CEF profile from reviewed, already-packaged Brave components.

Input layout is the Brave packager's <component-id>/list.txt and
<resources-component-id>/resources.json. This does not download, preprocess,
verify CRX signatures, run scriptlets, or authorize product activation.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re

from prepare_brave_catalog import CATALOG_REV, MAX_CATALOG, prepare
from verify_document_profile import MAX_LIST_BYTES, MAX_RESOURCE_BYTES, MAX_TOTAL_LIST_BYTES, read_pinned

RESOURCE_ID = "mfddibmblmbccpadfndgakiopmmhebop"


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def render(catalog: Path, lock: Path, lock_pin: str, packages: Path):
    approved = json.loads(read_pinned(lock, lock_pin, 64 * 1024))
    if not isinstance(approved, dict) or approved.get("schema") != 1:
        raise ValueError("unsupported component lock")
    if approved.get("catalog_revision") != CATALOG_REV:
        raise ValueError("catalog revision does not match pinned Windows profile")
    for key in ("packager_revision", "mirror_revision"):
        if not isinstance(approved.get(key), str) or not re.fullmatch(r"[a-f0-9]{40}", approved[key]):
            raise ValueError(f"missing reviewed {key}")
    pin = approved.get("catalog_sha256")
    selection = prepare(read_pinned(catalog, pin, MAX_CATALOG), pin)
    components = selection["components"]
    reviewed = approved.get("components")
    expected_ids = {item["upstream_component"] for item in components}
    if (len(expected_ids) != len(components) or not isinstance(reviewed, dict)
            or set(reviewed) != expected_ids | {RESOURCE_ID}):
        raise ValueError("reviewed lock does not cover exactly the Windows default components")

    payloads = {}

    def stage(component_id, filename, limit):
        if not re.fullmatch(r"[a-p]{32}", component_id):
            raise ValueError("invalid official component id")
        entry = reviewed[component_id]
        if (not isinstance(entry, dict) or not isinstance(entry.get("version"), str)
                or not re.fullmatch(r"[0-9]+(?:\.[0-9]+){0,3}", entry["version"])):
            raise ValueError(f"missing reviewed version: {component_id}")
        directory = packages / component_id
        file = directory / filename
        if directory.is_symlink() or file.is_symlink():
            raise ValueError("symbolic link in packaged component")
        data = read_pinned(file, entry.get("sha256"), limit)
        name = component_id + "-" + filename
        payloads[name] = data
        return {"file": name, "sha256": digest(data)}

    resources = stage(RESOURCE_ID, "resources.json", MAX_RESOURCE_BYTES)
    lists = []
    total = 0
    for item in components:
        mask = item["upstream_permission_mask"]
        if type(mask) is not int:
            raise ValueError("cannot infer an undeclared component permission mask")
        result = stage(item["upstream_component"], "list.txt", MAX_LIST_BYTES)
        total += len(payloads[result["file"]])
        if total > MAX_TOTAL_LIST_BYTES:
            raise ValueError("component lists exceed compiler limit")
        lists.append({**result, "permission_mask": mask,
                      "upstream_component": item["upstream_component"],
                      "upstream_first_party": item["upstream_first_party"]})
    profile = {
        "schema": 2, "resources": resources, "lists": lists,
        "provenance": {
            "catalog": selection["catalog"],
            "catalog_sha256": pin,
            "review_lock_sha256": lock_pin,
            "packager_revision": approved["packager_revision"],
            "mirror_revision": approved["mirror_revision"],
            "component_versions": {key: value["version"] for key, value in sorted(reviewed.items())},
            "production_authorized": False,
        },
    }
    return profile, payloads


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("catalog", "lock"):
        parser.add_argument(name, type=Path)
    parser.add_argument("lock_sha256")
    parser.add_argument("packages", type=Path)
    parser.add_argument("output", type=Path, help="new directory (never replace a known-good snapshot)")
    options = parser.parse_args()
    manifest, payloads = render(options.catalog, options.lock, options.lock_sha256, options.packages)
    options.output.mkdir()
    for name, data in payloads.items():
        (options.output / name).write_bytes(data)
    encoded = (json.dumps(manifest, indent=2) + "\n").encode("utf-8")
    (options.output / "profile.json").write_bytes(encoded)
    print(digest(encoded))


if __name__ == "__main__":
    main()
