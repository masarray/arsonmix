#!/usr/bin/env python3
"""Stage original approved mixer resources into a build directory, never publish."""
import argparse
import base64
import hashlib
import json
import re
import struct
from pathlib import Path
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]

def blob_hash(data):
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    manifest = json.loads((ROOT / "design-references/native-svg-mixer/assets.json").read_text())
    result = {}
    for name, entry in manifest["assets"].items():
        data = (ROOT / entry["path"]).read_bytes()
        if blob_hash(data) != entry["gitBlob"]:
            raise ValueError(f"Approved asset source drift: {name}")
        if "cssVariable" in entry:
            pattern = re.escape(entry["cssVariable"].encode()) + rb":url\(data:image/png;base64,([A-Za-z0-9+/=]+)\)"
            matches = re.findall(pattern, data)
            if len(matches) != 1:
                raise ValueError(f"Expected one inline PNG: {name}")
            data = base64.b64decode(matches[0], validate=True)
        if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
            raise ValueError(f"Invalid PNG: {name}")
        w, h = struct.unpack(">II", data[16:24])
        expected = {"keys": (228, 90), "pfl": (114, 30)}
        if name in expected and (w, h) != expected[name]:
            raise ValueError(f"Atlas dimension drift: {name}")
        if not (0 < w <= 1024 and 0 < h <= 1024):
            raise ValueError(f"Invalid asset dimensions: {name}")
        (out / f"{name}.png").write_bytes(data)
        result[name] = {"sha256": hashlib.sha256(data).hexdigest(), "width": w, "height": h,
                        "sourceGitBlob": entry["gitBlob"]}
    # Exact source SVG; resolve currentColor to the measured expanded rail colour.
    html = (ROOT / "site/preview-v2/index.html").read_text(encoding="utf-8")
    for name, cls in (("route", "io-icon"), ("fx", "fx-icon")):
        matches = re.findall(r'<svg class="rail-svg-icon ' + cls + r'"[^>]*>.*?</svg>', html, flags=re.S)
        if len(matches) != 1:
            raise ValueError(f"Expected one approved rail SVG: {name}")
        raw = matches[0].encode()
        svg = ET.fromstring(matches[0])
        if svg.attrib.get("viewBox") != "0 0 64 64":
            raise ValueError("Rail SVG viewBox drift")
        data = matches[0].replace('currentColor', '#f1f8fa').encode()
        (out / f"{name}.svg").write_bytes(data)
        result[name] = {"sha256": hashlib.sha256(data).hexdigest(),
                        "sourceSha256": hashlib.sha256(raw).hexdigest(), "viewBox": [0, 0, 64, 64]}
    # Preserve the exact original satin chassis PNG; source composer is authoritative.
    composer = (ROOT / "scripts/compose_operator_ux.py").read_bytes()
    grain_matches = re.findall(rb'--armix-grain:url\("data:image/png;base64,([A-Za-z0-9+/=]+)"\)', composer)
    if len(grain_matches) != 1:
        raise ValueError("Expected one approved grain texture")
    grain = base64.b64decode(grain_matches[0], validate=True)
    if hashlib.sha256(grain).hexdigest() != "f9513d386547cd662c01e4f6041f95423bef7c41bbfc91929ae1a85ca8a210d2":
        raise ValueError("Original approved grain drift")
    if struct.unpack(">II", grain[16:24]) != (256, 128):
        raise ValueError("Original grain dimension drift")
    (out / "grain.png").write_bytes(grain)
    result["grain"] = {"sha256": hashlib.sha256(grain).hexdigest(), "width": 256, "height": 128,
                       "sourceGitBlob": blob_hash(composer)}
    (out / "provenance.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print("PASS: 7 original PNGs (including grain) + 2 source SVG rail icons staged")

if __name__ == "__main__":
    main()
