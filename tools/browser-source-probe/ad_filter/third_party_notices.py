# SPDX-License-Identifier: AGPL-3.0-only
"""Produce bundled notices from the exact, locked Cargo registry dependencies."""
from pathlib import Path
import json
import subprocess
import sys
from assemble_easylist import REVISION

def main():
    output = Path(sys.argv[1])
    data = json.loads(subprocess.check_output(
        ["cargo", "metadata", "--locked", "--format-version=1"], encoding="utf-8"))
    notices = [
        "ArSonMix Browser ad filtering (not the full Brave Shields feature).",
        "EasyList authors, https://easylist.to/.",
        f"Source: https://github.com/easylist/easylist/tree/{REVISION}",
        "ArSonMix combines EasyList network sections and compiles them into a local ruleset.",
        "EasyList licensed CC BY-SA 3.0: https://creativecommons.org/licenses/by-sa/3.0/legalcode",
        "Unmodified Brave adblock-rust source: https://crates.io/crates/adblock/0.13.7",
    ]
    for package in sorted(data["packages"], key=lambda x: x["name"]):
        if not package["source"]:
            continue
        name, version = package["name"], package["version"]
        notices.append(f"\n--- {name} {version} / {package['license']} ---")
        notices.append(f"https://crates.io/crates/{name}/{version}")
        root = Path(package["manifest_path"]).parent
        for path in sorted(root.iterdir()):
            if path.is_file() and path.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE", "UNLICENSE", "COPYRIGHT")):
                notices.append(path.read_text(encoding="utf-8", errors="replace"))
    output.write_text("\n".join(notices) + "\n", encoding="utf-8")

if __name__ == "__main__":
    main()
