#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Prepare a reviewable build input profile from Brave's upstream catalog.

This tool does not download list content, declare a Shields-compatible runtime,
execute scriptlets, or grant permissions. Production admission needs reviewed
snapshots and checksums for every referenced input and separate renderer work.
"""
import argparse
import hashlib
import json
from pathlib import Path
from urllib.parse import urlsplit

CATALOG_REV = "70528df4d81c381d5b8073eabe52f3a9ef64489c"
CATALOG_URL = (
    "https://raw.githubusercontent.com/brave/adblock-resources/"
    f"{CATALOG_REV}/filter_lists/list_catalog.json"
)
MAX_CATALOG = 512 * 1024

def prepare(payload: bytes, expected_sha256: str) -> dict:
    if not 0 < len(payload) <= MAX_CATALOG:
        raise ValueError("catalog outside size limit")
    digest = hashlib.sha256(payload).hexdigest()
    if digest != expected_sha256.lower():
        raise ValueError("catalog checksum mismatch")
    catalog = json.loads(payload)
    if not isinstance(catalog, list) or not catalog or len(catalog) > 512:
        raise ValueError("invalid Brave catalog")
    selected = []
    ids = set()
    for row in catalog:
        if not isinstance(row, dict):
            raise ValueError("invalid catalog entry")
        platforms = row.get("platforms")
        if platforms is not None and (not isinstance(platforms, list)
                                      or not all(isinstance(v, str) for v in platforms)):
            raise ValueError("invalid platform metadata")
        if row.get("default_enabled") is not True or (platforms and "WINDOWS" not in platforms):
            continue
        identifier = row.get("uuid")
        component = row.get("list_text_component")
        sources = row.get("sources")
        mask = row.get("permission_mask")
        first_party = row.get("first_party_protections")
        langs = row.get("langs", [])
        if (not isinstance(identifier, str) or not identifier or identifier in ids
                or not isinstance(component, dict) or not isinstance(component.get("component_id"), str)
                or not isinstance(sources, list) or not sources or len(sources) > 128
                or (mask is not None and (type(mask) is not int or not 0 <= mask <= 255))
                or (first_party is not None and type(first_party) is not bool)
                or not isinstance(langs, list) or not all(isinstance(v, str) for v in langs)):
            raise ValueError("incomplete or ambiguous component metadata")
        urls = []
        for entry in sources:
            if not isinstance(entry, dict) or entry.get("format") != "Standard":
                raise ValueError("unsupported source format")
            url = entry.get("url")
            if not isinstance(url, str) or any(ord(c) <= 32 for c in url):
                raise ValueError("invalid source URL")
            p = urlsplit(url)
            if p.scheme != "https" or not p.hostname or p.username or p.password or p.fragment:
                raise ValueError("invalid source URL")
            urls.append(url)
        ids.add(identifier)
        selected.append({
            "id": identifier, "upstream_component": component["component_id"],
            "platforms": platforms, "languages": langs,
            "upstream_first_party": first_party, "upstream_permission_mask": mask,
            "source_urls": urls,
        })
    if "default" not in ids:
        raise ValueError("missing Windows default filter catalog entry")
    return {
        "platform": "WINDOWS", "catalog": CATALOG_URL, "catalog_sha256": digest,
        "bundling_allowed": False, "components": selected,
    }

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("catalog", type=Path)
    parser.add_argument("sha256", help="Expected SHA-256 from the independently reviewed input")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with args.catalog.open("rb") as fp:
        result = prepare(fp.read(MAX_CATALOG + 1), args.sha256)
    args.output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")

if __name__ == "__main__":
    main()
