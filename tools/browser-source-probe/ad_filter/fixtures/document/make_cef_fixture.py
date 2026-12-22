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

    resources = json.loads((src / "resources.json").read_text())
    resources += [
        {"name":"armix-fixture-start.js","aliases":[],"kind":{"mime":"application/javascript"},
         "content":"ZnVuY3Rpb24gYXJtaXhGaXh0dXJlU3RhcnQoKXt3aW5kb3cuX19hcm1peEZpeHR1cmVTdGFydD0od2luZG93Ll9fYXJtaXhGaXh0dXJlU3RhcnR8fDApKzE7fQ==",
         "dependencies":[],"permission":1},
        {"name":"noop.js","aliases":[],"kind":{"mime":"application/javascript"},
         "content":"KGZ1bmN0aW9uKCkgewogICAgJ3VzZSBzdHJpY3QnOwp9KSgpOwo=",
         "dependencies":[]}
    ]
    manifest = {
        "schema": 2,
        "resources": write("resources.json", json.dumps(resources,separators=(",",":")).encode("utf-8")),
        "lists": [dict(write("list.txt",
                             (src / "list.txt").read_bytes() + b"127.0.0.1##.test-sponsor\n"),
                       permission_mask=0, upstream_first_party=True),
                  dict(write("trusted.txt", b"127.0.0.1##+js(armix-fixture-start)\n"), permission_mask=1, upstream_first_party=True),
                  dict(write("additional.txt", b"|http://127.0.0.1:18764/blocked-marker.js|$script,redirect=noop.js\n|http://127.0.0.1:18765/blocked-marker.js|$script,redirect=noop.js\n##.generic-late\n"),permission_mask=0,upstream_first_party=False)],
    }
    profile = write("profile.json", json.dumps(manifest, separators=(",", ":")).encode("utf-8"))
    (out / "profile.sha256").write_text(profile["sha256"] + "\n", encoding="ascii")


if __name__ == "__main__":
    main(Path(sys.argv[1]))
