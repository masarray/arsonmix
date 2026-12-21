#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Build a CSS-only FIELD profile from redistributable, pinned EasyList source."""
import hashlib
import json
import re
import subprocess
import sys
from pathlib import Path

from assemble_easylist import REVISION


def stage(repo, out):
    def show(name):
        return subprocess.check_output(
            ["git", "-C", str(repo), "show", f"{REVISION}:{name}"]).decode("utf-8")

    names = re.findall(
        r"^%include easylist:(easylist(?:_adult)?/[a-z0-9_]+_hide(?:_abp)?\.txt)%$",
        show("easylist.template"), re.M,
    )
    if len(names) < 5 or len(set(names)) != len(names):
        raise ValueError("Incomplete EasyList cosmetic sources")

    rules = []
    for name in names:
        for line in show(name).splitlines():
            if line.startswith(("!", "[", "# ")) or len(line) > 2048:
                continue
            # Site-specific CSS hides and their exceptions only. No resources,
            # generic selectors, procedural extensions, or executable scripts.
            found = re.fullmatch(r"([A-Za-z0-9.,_~*-]+)(##|#@#)(.+)", line)
            if found and not found[3].startswith(("+", "^", "{", "$", "?")):
                rules.append(line)
    if len(rules) < 1_000:
        raise ValueError("Incomplete EasyList CSS profile")
    out.mkdir()
    payloads = {"easylist-css.txt": ("\n".join(rules) + "\n").encode("utf-8"),
                "resources.json": b"[]\n"}
    for name, data in payloads.items():
        (out / name).write_bytes(data)

    def pin(name):
        return {"file": name, "sha256": hashlib.sha256(payloads[name]).hexdigest()}

    profile = {"schema": 2, "resources": pin("resources.json"),
               "lists": [{**pin("easylist-css.txt"), "permission_mask": 0}],
               "sourceRevision": REVISION}
    (out / "profile.json").write_text(json.dumps(profile) + "\n", encoding="utf-8")
    print("FIELD_EASYLIST_CSS_PINNED", REVISION, len(rules))


if __name__ == "__main__":
    stage(*map(Path, sys.argv[1:]))
