# SPDX-License-Identifier: AGPL-3.0-only
"""Assemble only the pinned upstream EasyList network sections (no scriptlets)."""
from pathlib import Path
import re
import subprocess
import sys

REVISION = "fee5f101d836544c7c54dc07f963411083c63c91"

def main():
    repo, out = map(Path, sys.argv[1:])
    def show(ref):
        return subprocess.check_output(["git", "-C", str(repo), "show", ref]).decode("utf-8")
    names = re.findall(r"^%include easylist:(easylist(?:_adult)?/[a-z0-9_]+\.txt)%$",
                       show(f"{REVISION}:easylist.template"), re.M)
    names = [n for n in names if not any(word in n for word in ("_hide", "_popup"))]
    if len(names) < 10:
        raise SystemExit("Incomplete EasyList network rule snapshot")
    sources = [show(f"{REVISION}:{name}") for name in names]
    out.write_text("\n".join(sources) + "\n", encoding="utf-8", newline="\n")

if __name__ == "__main__":
    main()
