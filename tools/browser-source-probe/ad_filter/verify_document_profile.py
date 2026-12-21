#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Admit only a pinned local profile and the exact input bytes it declares."""
import hashlib
import json
from pathlib import Path
import re
import sys

MIB = 1024 * 1024
# The default upstream list exceeded the old 4 MiB fixture-era budget.
MAX_LIST_BYTES = 12 * MIB
MAX_TOTAL_LIST_BYTES = 24 * MIB
MAX_RESOURCE_BYTES = 8 * MIB


def read_pinned(path: Path, digest: str, limit: int) -> bytes:
    if not isinstance(digest, str) or not re.fullmatch(r"[0-9a-f]{64}", digest):
        raise ValueError("expected a lowercase SHA-256 pin")
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    if not 0 < len(data) <= limit:
        raise ValueError(f"invalid input size: {path.name}")
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"SHA-256 mismatch: {path.name}")
    return data


def verify(manifest: Path, expected: str) -> dict:
    profile = json.loads(read_pinned(manifest, expected, 64 * 1024))
    if not isinstance(profile, dict) or type(profile.get("schema")) is not int or profile["schema"] != 2:
        raise ValueError("unsupported document profile")
    files = []
    seen = set()

    def part(entry: dict, limit: int) -> bytes:
        if not isinstance(entry, dict):
            raise ValueError("invalid part")
        name = entry.get("file")
        if (not isinstance(name, str) or not re.fullmatch(r"[A-Za-z0-9_-][A-Za-z0-9_.-]{0,119}", name)
                or name.endswith(".") or name.casefold() in seen):
            raise ValueError("invalid or duplicate part filename")
        seen.add(name.casefold())
        files.append(name)
        path = manifest.parent / name
        if path.is_symlink():
            raise ValueError("symbolic-link profile input")
        return read_pinned(path, entry.get("sha256"), limit)

    resources = part(profile.get("resources"), MAX_RESOURCE_BYTES).decode("utf-8")
    lists = profile.get("lists")
    if not isinstance(lists, list) or not 1 <= len(lists) <= 32:
        raise ValueError("invalid component count")
    result = []
    total = 0
    for entry in lists:
        raw = part(entry, MAX_LIST_BYTES)
        total += len(raw)
        if total > MAX_TOTAL_LIST_BYTES:
            raise ValueError("combined lists exceed size limit")
        mask = entry.get("permission_mask")
        if type(mask) is not int or not 0 <= mask <= 255:
            raise ValueError("component permission mask missing or invalid")
        compiled = {"text": raw.decode("utf-8"), "permission_mask": mask}
        if "upstream_first_party" in entry:
            first_party = entry["upstream_first_party"]
            if first_party is not None and type(first_party) is not bool:
                raise ValueError("invalid upstream first-party policy")
            compiled["upstream_first_party"] = first_party is True
        result.append(compiled)
    if any("upstream_first_party" in entry for entry in result) and not all(
            "upstream_first_party" in entry for entry in result):
        raise ValueError("mixed classified and unclassified components")
    return {"files": files, "resources": resources, "lists": result}


if __name__ == "__main__":
    try:
        sys.stdout.buffer.write(json.dumps(verify(Path(sys.argv[1]), sys.argv[2]),
                                            ensure_ascii=False).encode("utf-8"))
    except (OSError, ValueError, IndexError) as error:
        sys.exit(str(error))
