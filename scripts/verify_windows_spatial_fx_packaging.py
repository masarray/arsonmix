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

from release_trust_manifest import BROWSER_SETUP_WEBVIEW_FX, NATIVE_BETA7_WINDOWS_FX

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


# The same C++ descriptor proof used in the full native FIELD, also
# applicable to WebView: the renderer and the compiled FX are independent.
FULL_FX_FLAGS = (
    *FLAGS, RAPPSON_FLAG, "ARMIX_NATIVE_ANTIVALS_CANDIDATE",
    "ARMIX_NATIVE_ENHANCER_CANDIDATE", "ARMIX_NATIVE_LIMITER_CANDIDATE",
    "ARMIX_NATIVE_KEYCONTROL_CANDIDATE", "ARMIX_NATIVE_HARMONY_V2_CANDIDATE",
    "ARMIX_SONKU_NATIVE_GUI_PILOT",
)
FULL_FX_CATALOG = {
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
# Historical fixture imports keep the two presentation proofs on one manifest.
ALL_NATIVE_FLAGS = FULL_FX_FLAGS
ALL_NATIVE_CATALOG = FULL_FX_CATALOG
SONKU_NATIVE_EDITOR_MARKERS = (b"SONKU_NATIVE_EDITOR_PRESENTED", b"JUCE_SVG_PNG")


def require_all_native_fx(cache: bytes, exe: bytes) -> list[str]:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    for flag in FULL_FX_FLAGS:
        if [line for line in lines if line.startswith(flag + ":")] != [flag + ":BOOL=ON"]:
            raise ValueError(f"FIELD_NATIVE_FX_FLAG_MISSING:{flag}")
    for effect, diagnostic in FULL_FX_CATALOG.items():
        marker = ("NATIVE_" + diagnostic + "_PREPARE_EXCEPTION").encode("ascii")
        if marker not in exe:
            raise ValueError(f"FIELD_NATIVE_FX_NOT_COMPILED:{effect}")
    for marker in SONKU_NATIVE_EDITOR_MARKERS:
        if marker not in exe:
            raise ValueError(f"FIELD_SONKU_SVG_NOT_COMPILED:{marker.decode()}")
    return list(FULL_FX_CATALOG)

WEBVIEW_EXCLUDED_FLAGS = (
    "ARMIX_NATIVE_MIXER_PILOT", "ARMIX_NATIVE_MIXER_PRIMARY",
    "ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD", "ARMIX_M9_BETA_QUALIFICATION",
    "ARMIX_M9_PRIVATE_RC",
)


def require_webview_full_fx(cache: bytes, exe: bytes, *, private_field: bool = False, browser_beta: bool = False,
                           require_bender: bool = False) -> list[str]:
    if require_bender and (not browser_beta or private_field):
        raise ValueError("BENDER_RELEASE_REQUIRES_PUBLIC_BROWSER_BETA")
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    for name, state in ([(flag, "ON") for flag in FULL_FX_FLAGS]
                        + [(flag, "OFF") for flag in WEBVIEW_EXCLUDED_FLAGS]):
        if [line for line in lines if line.startswith(name + ":")] != [f"{name}:BOOL={state}"]:
            raise ValueError(f"WEBVIEW_FULL_FX_CONFIG_MISMATCH:{name}")
    if b"WEBVIEW_AWAITING_GUI_READY" not in exe or b"NATIVE_PRIMARY_STARTUP_PASS" in exe:
        raise ValueError("WEBVIEW_DESKTOP_PROVENANCE_MISMATCH")
    if not all(marker in exe for marker in (b"SONKU_NATIVE_EDITOR_PRESENTED", b"JUCE_SVG_PNG")):
        raise ValueError("SONKU_NATIVE_EDITOR_NOT_COMPILED")
    for name, token in FULL_FX_CATALOG.items():
        if f"NATIVE_{token}_PREPARE_EXCEPTION".encode("ascii") not in exe:
            raise ValueError(f"WEBVIEW_FULL_FX_NOT_COMPILED:{name}")
    effects = list(FULL_FX_CATALOG)
    # The restored v1 editor is present in the new browser release.
    if private_field or browser_beta:
        effects[effects.index("Vocal Delay (legacy recall)")] = "Vocal Throw"
    if private_field:
        require_optic_field(cache, exe, required=True)
        effects.append("Voice Changer")
    elif require_optic_field(cache, exe, required=False):
        raise ValueError("WEBVIEW_PUBLIC_PRIVATE_FX_FORBIDDEN")
    if require_multiband_field(cache, exe, required=False):
        if not private_field:
            raise ValueError("WEBVIEW_PUBLIC_PRIVATE_FX_FORBIDDEN")
        effects.append("Multiband Dynamics")
    if require_dynamic_eq_field(cache, exe, required=False):
        if not private_field:
            raise ValueError("WEBVIEW_PUBLIC_PRIVATE_FX_FORBIDDEN")
        effects.append("Dynamic EQ")
    if require_bender_field(cache, exe, required=require_bender):
        if not (private_field or require_bender):
            raise ValueError("WEBVIEW_PUBLIC_PRIVATE_FX_FORBIDDEN")
        effects.append("ArSon Bender FLUX")
    if require_bender and tuple(effects) != BROWSER_SETUP_WEBVIEW_FX:
        raise ValueError("BROWSER_SETUP_NATIVE_INVENTORY_CONTRACT_MISMATCH")
    return effects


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


def rappson_configured(cache: bytes) -> bool:
    """Read the exact configured option; reject duplicate or ambiguous values."""
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    matches = [line for line in lines if line.startswith(RAPPSON_FLAG + ":")]
    if not matches or matches == [f"{RAPPSON_FLAG}:BOOL=OFF"]:
        return False
    if matches == [f"{RAPPSON_FLAG}:BOOL=ON"]:
        return True
    raise ValueError("RAPPSON_FEATURE_CONFIG_AMBIGUOUS")


def require_rappson_product(cache: bytes, executable: bytes, fonts: tuple[bytes, ...]) -> None:
    """Attest native catalog and exact embedded font bytes in any build profile."""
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


OPTIC_FLAG = "ARMIX_NATIVE_OPTIC_CANDIDATE"
OPTIC_MARKERS = (b"armix.builtin.optic.v1", b"NATIVE_OPTIC_PREPARE_EXCEPTION",
                 b"Saved Voice Changer state rejected; graph unchanged")


def require_optic_field(cache: bytes, executable: bytes, required: bool) -> bool:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    matches = [line for line in lines if line.startswith(OPTIC_FLAG + ":")]
    enabled = matches == [f"{OPTIC_FLAG}:BOOL=ON"]
    if not enabled and matches not in ([], [f"{OPTIC_FLAG}:BOOL=OFF"]):
        raise ValueError("OPTIC_CONFIG_AMBIGUOUS")
    if required and not enabled:
        raise ValueError("OPTIC_FIELD_FEATURE_DISABLED")
    if enabled:
        if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
            raise ValueError("OPTIC_FIELD_NOT_GUI_EXE")
        for marker in OPTIC_MARKERS:
            if marker not in executable:
                raise ValueError(f"OPTIC_FIELD_CATALOG_MISSING:{marker.decode()}")
    elif any(marker in executable for marker in OPTIC_MARKERS):
        raise ValueError("OPTIC_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE")
    return enabled


MULTIBAND_FLAG = "ARMIX_NATIVE_MULTIBAND_CANDIDATE"
MULTIBAND_MARKERS = (b"armix.builtin.multiband-dynamics.v1",
                     b"NATIVE_MULTIBAND_PREPARE_EXCEPTION",
                     b"Saved Multiband Dynamics state rejected; graph unchanged")


def require_multiband_field(cache: bytes, executable: bytes, required: bool) -> bool:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    matches = [line for line in lines if line.startswith(MULTIBAND_FLAG + ":")]
    enabled = matches == [f"{MULTIBAND_FLAG}:BOOL=ON"]
    if not enabled and matches not in ([], [f"{MULTIBAND_FLAG}:BOOL=OFF"]):
        raise ValueError("MULTIBAND_CONFIG_AMBIGUOUS")
    if required and not enabled:
        raise ValueError("MULTIBAND_FIELD_FEATURE_DISABLED")
    if enabled:
        if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
            raise ValueError("MULTIBAND_FIELD_NOT_GUI_EXE")
        for marker in MULTIBAND_MARKERS:
            if marker not in executable:
                raise ValueError(f"MULTIBAND_FIELD_CATALOG_MISSING:{marker.decode()}")
    elif any(marker in executable for marker in MULTIBAND_MARKERS):
        raise ValueError("MULTIBAND_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE")
    return enabled


DYNAMIC_EQ_FLAG = "ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE"
DYNAMIC_EQ_MARKERS = (b"armix.builtin.dynamic-eq.v1",
                     b"NATIVE_DEQ_PREPARE_EXCEPTION",
                     b"Saved Dynamic EQ state rejected; graph unchanged")
# The optional recipe retains the catalog identity even with the processor off.
# These diagnostic literals belong to the actual guarded NativeBuiltInFx row.
DYNAMIC_EQ_DESCRIPTOR_MARKERS = (*DYNAMIC_EQ_MARKERS[1:],
                                 b"NATIVE_DEQ_HOST_UNAVAILABLE", b"NATIVE_DEQ_DEVICE_CHANGED",
                                 b"NATIVE_DEQ_UNSUPPORTED_AUDIO_FORMAT", b"NATIVE_DEQ_PREPARE_REJECTED")


def require_dynamic_eq_field(cache: bytes, executable: bytes, required: bool) -> bool:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    matches = [line for line in lines if line.startswith(DYNAMIC_EQ_FLAG + ":")]
    enabled = matches == [f"{DYNAMIC_EQ_FLAG}:BOOL=ON"]
    if not enabled and matches not in ([], [f"{DYNAMIC_EQ_FLAG}:BOOL=OFF"]):
        raise ValueError("DYNAMIC_EQ_CONFIG_AMBIGUOUS")
    if required and not enabled:
        raise ValueError("DYNAMIC_EQ_FIELD_FEATURE_DISABLED")
    if enabled:
        if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
            raise ValueError("DYNAMIC_EQ_FIELD_NOT_GUI_EXE")
        for marker in DYNAMIC_EQ_MARKERS:
            if marker not in executable:
                raise ValueError(f"DYNAMIC_EQ_FIELD_CATALOG_MISSING:{marker.decode()}")
    elif any(marker in executable for marker in DYNAMIC_EQ_DESCRIPTOR_MARKERS):
        raise ValueError("DYNAMIC_EQ_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE")
    return enabled


BENDER_FLAG = "ARMIX_NATIVE_BENDER_CANDIDATE"
BENDER_MARKERS = (b"armix.builtin.bender.v1", b"NATIVE_BENDER_PREPARE_EXCEPTION",
                  b"Saved FLUX state rejected; graph unchanged")


def require_bender_field(cache: bytes, executable: bytes, required: bool) -> bool:
    lines = cache.decode("utf-8-sig", errors="strict").splitlines()
    matches = [line for line in lines if line.startswith(BENDER_FLAG + ":")]
    enabled = matches == [f"{BENDER_FLAG}:BOOL=ON"]
    if not enabled and matches not in ([], [f"{BENDER_FLAG}:BOOL=OFF"]):
        raise ValueError("BENDER_CONFIG_AMBIGUOUS")
    if required and not enabled:
        raise ValueError("BENDER_FIELD_FEATURE_DISABLED")
    if enabled:
        if len(executable) < 4 * 1024 * 1024 or not executable.startswith(b"MZ"):
            raise ValueError("BENDER_FIELD_NOT_GUI_EXE")
        for marker in BENDER_MARKERS:
            if marker not in executable:
                raise ValueError(f"BENDER_FIELD_CATALOG_MISSING:{marker.decode()}")
    elif any(marker in executable for marker in BENDER_MARKERS[1:]):
        raise ValueError("BENDER_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE")
    return enabled


def require_native_rc_version(cache: bytes, version: str) -> None:
    """Match the explicitly supported version to exactly one compiled cache entry."""
    supported = {"0.5.0-beta.7", "0.5.0-beta.8", "0.5.0-beta.9", "0.5.0-beta.10",
                 "0.5.0-beta.11", "0.5.0-beta.12", "0.5.0-beta.13", "0.5.0-beta.14", "0.5.0-beta.15", "0.5.0-beta.16", "0.5.0-beta.18", "0.5.0-beta.19", "0.5.0-beta.20"}
    version_entries = [row for row in cache.decode("utf-8-sig").splitlines()
                       if row.startswith("ARMIX_NATIVE_WINDOWS_RC_APP_VERSION:")]
    if version not in supported or version_entries != [
            f"ARMIX_NATIVE_WINDOWS_RC_APP_VERSION:INTERNAL={version}"]:
        raise ValueError("NATIVE_RC_APP_VERSION_MISMATCH")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--exe", type=Path, required=True)
    parser.add_argument("--scene-dir", type=Path, default=Path("assets/imersip/scenes"))
    parser.add_argument("--require-rappson", action="store_true", default=os.environ.get("FIELD_PREVIEW") == "true")
    parser.add_argument("--native-fx-receipt", type=Path, help="Require full integrated native inventory")
    parser.add_argument("--native-beta7-rc", action="store_true", help="Verify the restricted Native RC PE inventory")
    parser.add_argument("--webview-full-fx-receipt", type=Path)
    parser.add_argument("--webview-private-field", action="store_true")
    parser.add_argument("--webview-browser-beta", action="store_true")
    parser.add_argument("--require-bender", action="store_true")
    args = parser.parse_args(argv)
    if args.webview_private_field and not args.webview_full_fx_receipt:
        parser.error("--webview-private-field requires --webview-full-fx-receipt")
    if args.require_bender and (not args.webview_full_fx_receipt or not args.webview_browser_beta
                                or args.webview_private_field):
        parser.error("--require-bender requires the public WebView Browser beta inventory")
    if args.native_beta7_rc and (not args.native_fx_receipt or args.webview_full_fx_receipt or
                                 os.environ.get("FIELD_PREVIEW")):
        parser.error("Native RC requires its native receipt and excludes private FIELD")
    try:
        scenes = {name: (args.scene_dir / (name + ".png")).read_bytes() for name in SCENES}
        cache = (args.build_dir / "CMakeCache.txt").read_bytes()
        executable = args.exe.read_bytes()
        result = require_spatial_products(cache, executable, scenes)
        configured = rappson_configured(cache)
        if args.require_rappson or configured:
            require_rappson_product(cache, executable, tuple(path.read_bytes() for path in RAPPSON_FONTS))
            print("RAPPSON_NATIVE_BINARY_PASS catalog=armix.builtin.rappson.v1 fonts=Inter,Doto")
            if os.environ.get("FIELD_PREVIEW") == "true":
                print("RAPPSON_NATIVE_FIELD_BINARY_PASS catalog=armix.builtin.rappson.v1 fonts=Inter,Doto")
        elif any(marker in executable for marker in RAPPSON_MARKERS[1:]):
            raise ValueError("RAPPSON_NATIVE_CATALOG_WITHOUT_CONFIGURED_FEATURE")
        if require_optic_field(cache, executable, os.environ.get("FIELD_PREVIEW") == "true"):
            print("OPTIC_NATIVE_BINARY_PASS catalog=armix.builtin.optic.v1")
        # Legacy full-FX lanes retain their inventory; the new private
        # Multiband profile explicitly requires its compiled native entry.
        if require_multiband_field(cache, executable, os.environ.get("FIELD_PREVIEW") == "true" and args.webview_private_field):
            print("MULTIBAND_NATIVE_BINARY_PASS catalog=armix.builtin.multiband-dynamics.v1")
        if require_dynamic_eq_field(cache, executable, os.environ.get("FIELD_PREVIEW") == "true"):
            print("DYNAMIC_EQ_NATIVE_BINARY_PASS catalog=armix.builtin.dynamic-eq.v1")
        if require_bender_field(cache, executable, os.environ.get("FIELD_PREVIEW") == "true"):
            print("BENDER_NATIVE_BINARY_PASS catalog=armix.builtin.bender.v1")
        if args.require_bender:
            for name in ("compact_plate_v36.png", "expanded_plate_v36.png"):
                asset = (Path("assets/fx/bender-v36") / name).read_bytes()
                if not asset.startswith(PNG_MAGIC) or asset not in executable:
                    raise ValueError(f"BENDER_RELEASE_ARTWORK_NOT_EMBEDDED:{name}")
        if args.webview_full_fx_receipt:
            if args.webview_browser_beta and (args.webview_private_field or
                    b"ARMIX_BROWSER_WORKSPACE:BOOL=ON" not in cache):
                raise ValueError("Browser beta requires the public WebView profile with CEF")
            effects = require_webview_full_fx(cache, executable, private_field=args.webview_private_field,
                                              browser_beta=args.webview_browser_beta, require_bender=args.require_bender)
            args.webview_full_fx_receipt.write_text(json.dumps({
                "evidence": "CONFIGURED_CACHE_AND_COMPILED_PE",
                "mixerPresentation": "WEBVIEW_DESKTOP_PROFILE",
                "exeSha256": result["exeSha256"],
                "nativeFx": effects,
                "launchVerified": False,
            }, indent=2) + "\n", encoding="utf-8")
            print(f"WEBVIEW_FULL_FX_COMPILED_PASS entries={len(effects)}")
        if args.native_fx_receipt:
            inventory = require_all_native_fx(cache, executable)
            if args.native_beta7_rc:
                require_native_rc_version(cache, os.environ.get("ARMIX_NATIVE_RC_VERSION", ""))
                for check in (require_optic_field, require_dynamic_eq_field):
                    if check(cache, executable, required=False):
                        raise ValueError("NATIVE_RC_PRIVATE_AUDITION_FORBIDDEN")
                require_bender_field(cache, executable, required=True)
                inventory[inventory.index("Vocal Delay (legacy recall)")] = "Vocal Throw"
                require_multiband_field(cache, executable, required=True)
                inventory.extend(("ArSon Bender FLUX", "Multiband Dynamics"))
                if tuple(inventory) != NATIVE_BETA7_WINDOWS_FX:
                    raise ValueError("NATIVE_RC_APPROVED_INVENTORY_MISMATCH")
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
