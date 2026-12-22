# SPDX-License-Identifier: AGPL-3.0-only
"""Build the disposable loopback-only synthetic CEF test profile."""
import hashlib
import json
from pathlib import Path
import sys


def main(out: Path) -> None:
    out.mkdir(parents=True)
    src = Path(__file__).resolve().parent

    def write(name: str, data: bytes) -> dict:
        (out / name).write_bytes(data)
        return {"file": name, "sha256": hashlib.sha256(data).hexdigest()}

    manifest = {
        "schema": 2,
        "resources": write("resources.json", (src / "resources.json").read_bytes()),
        "lists": [dict(write("list.txt",
                             (src / "list.txt").read_bytes() + b"127.0.0.1##.test-sponsor\non.armix.test##.test-sponsor\noff.armix.test##.test-sponsor\ninherited.armix.test##.test-sponsor\n"),
                       permission_mask=0, upstream_first_party=True),
                  dict(write("explicit-first-party.txt", b"shields-blocked-beacon.png$image\n"),
                       permission_mask=0, upstream_first_party=False)],
    }
    profile = write("profile.json", json.dumps(manifest, separators=(",", ":")).encode("utf-8"))
    (out / "profile.sha256").write_text(profile["sha256"] + "\n", encoding="ascii")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
