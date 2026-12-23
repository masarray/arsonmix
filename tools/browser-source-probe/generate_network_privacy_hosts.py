# SPDX-License-Identifier: AGPL-3.0-only
"""Offline conversion of the exact reviewed AdAway data."""
import argparse
import hashlib
import re
from pathlib import Path

SIZE = 243397
HASH = "ab12df220d2c20e659b66e65f8a015cb4c6eafa863d7312c605d7efefbe93d55"
EXPECTED_HOSTS = 6538
MEDIA = ("youtube.com", "youtube-nocookie.com", "googlevideo.com", "ytimg.com",
         "youtu.be", "spotify.com", "scdn.co", "spotifycdn.com", "apple.com", "mzstatic.com")
LABEL = re.compile(r"[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\Z")


def parse(data: bytes) -> list[str]:
    if len(data) != SIZE or hashlib.sha256(data).hexdigest() != HASH:
        raise ValueError("AdAway data does not match the reviewed pin")
    hosts = set()
    for line in data.decode("utf-8", errors="strict").splitlines():
        row = line.partition("#")[0].split()
        if not row or row in (["127.0.0.1", "localhost"], ["::1", "localhost"]):
            continue
        if len(row) != 2 or row[0] not in ("127.0.0.1", "0.0.0.0"):
            raise ValueError("unsupported hosts record")
        host = row[1].lower()
        labels = host.split(".")
        if len(host) > 253 or len(labels) < 2 or not all(LABEL.fullmatch(label) for label in labels):
            raise ValueError("invalid hostname")
        hosts.add(host)
    if len(hosts) != EXPECTED_HOSTS:
        raise ValueError("unexpected distinct host count")
    return sorted(h for h in hosts if not any(h == d or h.endswith("." + d) for d in MEDIA))


def render(hosts: list[str]) -> str:
    return ("// AdAway hosts data: CC BY 3.0. See docs/BROWSER_NETWORK_PRIVACY_QUALIFICATION.md\n"
            "#pragma once\n#include <array>\n#include <string_view>\n"
            "namespace armix::browser::privacy {\n"
            + f"inline constexpr std::array<std::string_view,{len(hosts)}> adAwayHosts{{{{\n"
            + "".join(f'    "{host}",\n' for host in hosts)
            + "}};\n}\n")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hosts", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    with args.hosts.open("rb") as source:
        data = source.read(SIZE + 1)
    try:
        hosts = parse(data)
    except ValueError as e:
        parser.error(str(e))
    args.output.write_text(render(hosts), encoding="ascii", newline="\n")


if __name__ == "__main__":
    main()
