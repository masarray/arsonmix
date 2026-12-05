#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Fail closed unless the DISTRIBUTED Windows GUI contains both approved spatial FX.

A successful CTest or a source/header check is insufficient: ImmerSIB is
conditionally omitted from NativeBuiltInFx when CMake's default option is OFF.
Read the exact configured cache AND the built PE: require native catalog-only
diagnostic literals and every original scene PNG embedded by JUCE BinaryData.

This is an offline distribution verifier, never an audio-thread component.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys

FLAGS = ("ARMIX_IMMERSIB_RELEASE_CANDIDATE", "ARMIX_SONKU_APPROVED_P99_MAIN")
# Markers exclusively owned by the C++ native descriptor, not by JS preview.
NATIVE_CATALOG_MARKERS = (
    b"armix.builtin.imersip.v1",
    b"NATIVE_IMERSIP_PREPARE_EXCEPTION",
    b"Saved ImmerSIB IMRS state rejected; graph unchanged",
    b"NATIVE_SONKU_PREPARE_EXCEPTION",
)
SCENES = (
    "scene_live_concert",
    "scene_royal_concert_hall",
    "scene_arena_thunder",
    "scene_front_row_power",
    "scene_symphonic_palace",
    "scene_velvet_cinema",
)
PNG_MAGIC = b"\x89PNG\r\n\x1a\n"
RAPPSON_FLAG = "ARMIX_NATIVE_RAPPSON_CANDIDATE"
RAPPSON_MARKERS = (b"armix.builtin.rappson.v1", b"NATIVE_RAPPSON_PREPARE_EXCEPTION",
                   b"Saved RappSon state rejected; graph unchanged")
RAPPSON_FONTS = (Path("assets/fx/reverb/Inter-Regular.ttf"),
                 Path("assets/fx/sonku-native/flagship-v2/Doto.ttf"))


# Newest integrated owner FIELD, not an official release profile. Native-only
# diagnostics are taken from the canonical C++ descriptors, not web labels.
ALL_NATIVE_FLAGS = (
    *FLAGS, RAPPSON_FLAG, "ARMIX_NATIVE_ANTIVALS_CANDIDATE",
    "ARMIX_NATIVE_ENHANCER_CANDIDATE", "ARMIX_NATIVE_LIMITER_CANDIDATE",
    "ARMIX_NATIVE_KEYCONTROL_CANDIDATE", "ARMIX_NATIVE_HARMONY_V2_CANDIDATE",
    "ARMIX_SONKU_NATIVE_GUI_PILOT",
)
ALL_NATIVE_CATALOG = {
    "KeyControl": "KEYCONTROL", "Parametric EQ": "EQ",
    "Graphic EQ 31": "GEQ31", "Compressor": "COMP", "Limiter": "LIMITER",
    "Auto Ducker": "DUCKER", "Anti Noiz": "AN", "AntiVals": "AV",
    "RappSon Smart": "RAPPSON", "Harmonice": "HARMONY", "Harmony V2": "HARMONY_V2",
    "Vocal Delay (legacy recall)": "THROW", "Vocal Delay": "VD",
    "Vocal Delay Return": "VD_RETURN", "Reverb-Sis": "VREV",
    "Reverb-Sis Return": "VREV_RETURN", "8D-SonKu": "SONKU",
    "ImmerSIB": "IMERSIP", "Guitar FX Rig": "GFX", "de-Ezzer": "DEZ",
    "Enhancer": "ENHANCER",
}
SONKU_NATIVE_EDITOR_MARKERS = (b"SONKU_NATIVE_EDITOR_PRESENTED", b"JUCE_SVG_PNG")


def require_all_native_fx(cache: bytes, exe: bytes) -> list[str]:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    for flag in ALL_NATIVE_FLAGS:
        if [line for line in lines if line.startswith(flag + ":")] != [flag + ":BOOL=ON"]:
            raise ValueError(f"FIELD_NATIVE_FX_FLAG_MISSING:{flag}")
    for effect, diagnostic in ALL_NATIVE_CATALOG.items():
        marker = ("NATIVE_" + diagnostic + "_PREPARE_EXCEPTION").encode("ascii")
        if marker not in exe:
            raise ValueError(f"FIELD_NATIVE_FX_NOT_COMPILED:{effect}")
    for marker in SONKU_NATIVE_EDITOR_MARKERS:
        if marker not in exe:
            raise ValueError(f"FIELD_SONKU_SVG_NOT_COMPILED:{marker.decode()}")
    return list(ALL_NATIVE_CATALOG)



def require_spatial_products(cache: bytes, executable: bytes, scenes: dict[str, bytes]) -> dict[str, str]:
    """Validate real build products; raise ValueError on any missing evidence."""
    cache_lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    for flag in FLAGS:
        matches = [line for line in cache_lines if line.startswith(flag + ":")]
        if matches != [f"{flag}:BOOL=ON"]:
            raise ValueError(f"SPATIAL_FEATURE_DISABLED_OR_UNVERIFIED:{flag}")
    if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
        raise ValueError("SPATIAL_NOT_ACTUAL_WIN64_GUI_EXE")
    for marker in NATIVE_CATALOG_MARKERS:
        if marker not in executable:
            raise ValueError(f"SPATIAL_NATIVE_CATALOG_NOT_EMBEDDED:{marker.decode()}")
    for name in SCENES:
        data = scenes.get(name)
        if not data or not data.startswith(PNG_MAGIC) or len(data) < 100:
            raise ValueError(f"SPATIAL_SCENE_INVALID_OR_MISSING:{name}")
        if executable.find(data) < 0:
            raise ValueError(f"SPATIAL_SCENE_NOT_IN_COMPILED_GUI:{name}")
    return {
        "source": "CONFIGURED_CACHE_AND_COMPILED_PE",
        "catalogId": "armix.builtin.imersip.v1",
        "sceneCount": str(len(SCENES)),
        "exeSha256": hashlib.sha256(executable).hexdigest(),
    }


def require_rappson_product(cache: bytes, executable: bytes, fonts: tuple[bytes, ...]) -> None:
    """Private FIELD: attest native catalog and actual embedded font bytes."""
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    if [line for line in lines if line.startswith(RAPPSON_FLAG + ":")] != [f"{RAPPSON_FLAG}:BOOL=ON"]:
        raise ValueError("RAPPSON_FIELD_FEATURE_DISABLED_OR_UNVERIFIED")
    if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
        raise ValueError("RAPPSON_FIELD_NOT_GUI_EXE")
    for marker in RAPPSON_MARKERS:
        if marker not in executable:
            raise ValueError(f"RAPPSON_FIELD_CATALOG_MISSING:{marker.decode()}")
    if len(fonts) != len(RAPPSON_FONTS):
        raise ValueError("RAPPSON_FIELD_FONT_COUNT")
    for path, data in zip(RAPPSON_FONTS, fonts):
        if len(data) < 1024 or data[:4] not in (b"\x00\x01\x00\x00", b"OTTO") or data not in executable:
            raise ValueError(f"RAPPSON_FIELD_FONT_MISSING:{path.name}")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--scene-dir", type=Path, default=Path("assets/imersip/scenes"))
    parser.add_argument("--require-rappson", action="store_true", default=os.environ.get("FIELD_PREVIEW") == "true")
    parser.add_argument("--native-fx-receipt", type=Path, help="Require full integrated FIELD inventory")
    args = parser.parse_args(argv)
    try:
        scenes = {name: (args.scene_dir / (name + ".png")).read_bytes() for name in SCENES}
        cache = (args.build_dir / "CMakeCache.txt").read_bytes()
        executable = args.exe.read_bytes()
        result = require_spatial_products(cache, executable, scenes)
        if args.require_rappson:
            require_rappson_product(cache, executable, tuple(path.read_bytes() for path in RAPPSON_FONTS))
            print("RAPPSON_NATIVE_FIELD_BINARY_PASS catalog=armix.builtin.rappson.v1 fonts=Inter,Doto")
        if args.native_fx_receipt:
            inventory = require_all_native_fx(cache, executable)
            args.native_fx_receipt.write_text(json.dumps({
                "evidence": "CMAKE_CACHE_AND_NATIVE_DESCRIPTORS_IN_DISTRIBUTED_EXE",
                "exeSha256": result["exeSha256"], "nativeFx": inventory,
                "sonkuNativeEditor": "JUCE_SVG_PNG",
            }, indent=2) + "\n", encoding="utf-8")
            print(f"INTEGRATED_FIELD_NATIVE_FX_BINARY_PASS entries={len(inventory)}")

    except (OSError, UnicodeDecodeError, ValueError) as error:
        print(f"WINDOWS_SPATIAL_PRODUCT_FAT_REJECTED: {error}", file=sys.stderr)
        return 1
    print(
        "WINDOWS_SPATIAL_PRODUCT_FAT_PASS "
        "SonKu=P9.9 ImmerSIB=armix.builtin.imersip.v1 "
        f"embeddedScenes={result['sceneCount']} EXE_SHA256={result['exeSha256']}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
