#!/usr/bin/env python3
"""Materialize approved ArSonMix icon package in Git, not just build output."""
from __future__ import annotations
import argparse
import filecmp
import struct
from generate_brand_icons import read_png
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "assets/icon/brand-master-1024.png"
ICON_DIR = ROOT / "assets/icon"
SITE_DIR = ROOT / "site"
SIZES = (16, 24, 32, 48, 64, 128, 180, 192, 256, 512, 1024)
WEB = ("favicon.ico", "favicon-16x16.png", "favicon-32x32.png",
       "apple-touch-icon.png", "android-chrome-192x192.png",
       "android-chrome-512x512.png", "site.webmanifest")
BUNDLE = tuple(f"arsonmix-{n}.png" for n in SIZES) + WEB

class _RawPNG:
    def __init__(self, data: bytes):
        self.data = data

    def read_bytes(self):
        return self.data


def _ico_pixels(path: Path):
    data = path.read_bytes()
    reserved, kind, count = struct.unpack_from("<HHH", data)
    if (reserved, kind, count) != (0, 1, 7):
        raise ValueError("Unexpected brand ICO directory")
    frames = []
    next_offset = 6 + 16 * count
    for i in range(count):
        w, h, colors, reserved, planes, depth, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16*i)
        if (w != h or colors or reserved or planes != 1 or depth != 32
                or offset != next_offset or length <= 0 or offset + length > len(data)):
            raise ValueError("Malformed brand ICO frame")
        size, rows = read_png(_RawPNG(data[offset:offset+length]))
        if size != (w or 256):
            raise ValueError("Incorrect icon frame dimensions")
        frames.append((size, rows))
        next_offset += length
    if next_offset != len(data):
        raise ValueError("Unexpected trailing ICO data")
    return frames


def _same_asset(source: Path, destination: Path) -> bool:
    # Independently compare all RGBA pixels; PNG/zlib filter choices and
    # compressed byte streams are not part of the visual contract.
    if not destination.is_file():
        return False
    if source.suffix == ".png":
        return read_png(source) == read_png(destination)
    if source.suffix == ".ico":
        return _ico_pixels(source) == _ico_pixels(destination)
    return filecmp.cmp(source, destination, shallow=False)


def run(check: bool) -> None:
    with tempfile.TemporaryDirectory(prefix="arsonmix-icon-sync-") as temp:
        stage = Path(temp)
        subprocess.run([sys.executable, str(ROOT / "scripts/generate_brand_icons.py"),
                        "--source", str(SOURCE), "--out", str(stage)], check=True)
        destinations = [(name, ICON_DIR / name) for name in BUNDLE]
        destinations += [("favicon.ico", ICON_DIR / "arsonmix-app.ico"),
                         ("arsonmix-128.png", ICON_DIR / "brand-source-128.png"),
                         ("arsonmix-512.png", ICON_DIR / "brand-512.png")]
        destinations += [("arsonmix-48.png", SITE_DIR / "arsonmix-48.png")]
        destinations += [("arsonmix-128.png", SITE_DIR / "arsonmix-128.png")]
        destinations += [(name, SITE_DIR / name) for name in WEB]
        problems = []
        for generated, destination in destinations:
            source = stage / generated
            if check:
                if not _same_asset(source, destination):
                    problems.append(str(destination.relative_to(ROOT)))
            else:
                destination.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(source, destination)
        # The large display logo is derived directly from the 1024px master,
        # never by upscaling taskbar art.
        hero_source = ICON_DIR / "brand-512.png"
        hero_target = SITE_DIR / "brand-512.png"
        if check:
            if not hero_source.is_file() or not hero_target.is_file() or not filecmp.cmp(hero_source, hero_target, shallow=False):
                problems.append("site/brand-512.png")
        else:
            shutil.copyfile(hero_source, hero_target)
        if problems:
            raise SystemExit("Icon package missing or stale: " + ", ".join(problems))
        print("ARSONMIX_ICON_PACKAGE_" + ("VERIFIED" if check else "MATERIALIZED"),
              len(destinations), "artifacts")

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--check", action="store_true")
    run(parser.parse_args().check)
