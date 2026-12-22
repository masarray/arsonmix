# SPDX-License-Identifier: AGPL-3.0-only
"""Pinned MIT PhishDestroy primary-active domain snapshot; no user URLs leave the app."""
from pathlib import Path
import argparse
import hashlib
import re
import struct
import urllib.request

REV = "67f1fb7dc8f330759b6e972f8f1ae88373386fcf"
PATH = "rootlist/formats/primary_active/domains.txt"
SOURCE = f"https://raw.githubusercontent.com/phishdestroy/destroylist/{REV}/{PATH}"
SHA256 = "5c25727a3208bdb94cf389224e5665da8990d4703de6600d4b9b28f3d9103698"
SIZE = 2964390
COUNT = 128807
DOMAIN = re.compile(rb"(?=.{1,253}$)(?:[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.)+[a-z](?:[a-z0-9-]{0,61}[a-z0-9])?$")

def admit(raw):
    if len(raw) != SIZE or hashlib.sha256(raw).hexdigest() != SHA256:
        raise ValueError("pinned phishing snapshot bytes differ")
    domains = [x for x in raw.splitlines() if x and not x.startswith(b"#")]
    if len(domains) != COUNT or any(not DOMAIN.fullmatch(x) for x in domains):
        raise ValueError("phishing snapshot schema/count mismatch")
    if any(a >= b for a, b in zip(domains, domains[1:])):
        raise ValueError("phishing snapshot must be unique and strictly sorted")
    data, offsets = bytearray(), bytearray()
    for host in domains:
        offsets.extend(struct.pack("<I", len(data)))
        data.extend(host + b"\n")
    offsets.extend(struct.pack("<I", len(data)))
    return bytes(data), bytes(offsets)

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--download", type=Path)
    p.add_argument("--verify", type=Path)
    p.add_argument("--out", type=Path)
    a = p.parse_args()
    if a.download:
        if a.download.exists():
            raise ValueError("refuse to replace source snapshot")
        with urllib.request.urlopen(SOURCE, timeout=30) as r:
            if r.geturl() != SOURCE:
                raise ValueError("unexpected phishing source redirect")
            raw = r.read(SIZE + 1)
        admit(raw)
        with a.download.open("xb") as out:
            out.write(raw)
        print("PINNED_PHISHING_SOURCE", REV, SHA256, COUNT)
    elif a.verify and a.out:
        with a.verify.open("rb") as f:
            raw = f.read(SIZE + 1)
        data, offsets = admit(raw)
        (a.out / "phishing-domains.dat").write_bytes(data)
        (a.out / "phishing-offsets.dat").write_bytes(offsets)
        print("PINNED_PHISHING_DOMAIN_TABLE", COUNT, SHA256)
    else:
        p.error("use --download or --verify and --out")

if __name__ == "__main__":
    main()
