#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Assert actual no-WebView build configuration and bytes of the FIELD PE."""
import argparse
import hashlib
import json
import mmap
from pathlib import Path
import xml.etree.ElementTree as ET


def check(build: Path, exe: Path):
    cfg = (build / "CMakeCache.txt").read_text(encoding="utf-8")
    wanted = ("ARMIX_NATIVE_MIXER_PRIMARY:BOOL=ON", "ARMIX_NATIVE_MIXER_PILOT:BOOL=ON",
              "ARMIX_NATIVE_WEBVIEW_FREE:BOOL=ON")
    if not all(x in cfg.splitlines() for x in wanted) or (build / "approved_gui").exists():
        raise ValueError("not the clean opt-in native-only build")
    project = build / "ARMixConsole.vcxproj"
    xml = ET.parse(project)
    needed = {"JUCE_WEB_BROWSER=0", "JUCE_USE_WIN_WEBVIEW2=0",
              "JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=0",
              "ARMIX_NATIVE_TITANIUM_EQ=1", "ARMIX_NATIVE_TITANIUM_COMP=1"}
    flags = [{token.strip() for token in (c.text or "").split(";")} for item in xml.iter()
             if item.tag.endswith("}ItemDefinitionGroup")
             and "Release|x64" in item.attrib.get("Condition", "")
             for c in item.iter() if c.tag.endswith("}PreprocessorDefinitions")]
    if not any(needed <= f for f in flags):
        raise ValueError("native application compiler flags are not verified")
    assets = [
        Path("assets/fx/titanium-compressor/compressor_knob.png"),
        Path("assets/fx/titanium-compressor/compressor_brushed.jpg"),
        Path("assets/fx/titanium-eq/eq_knob.png"),
        Path("assets/fx/titanium-eq/eq_brushed.jpg"),
    ]
    with exe.open("rb") as source, mmap.mmap(source.fileno(), 0, access=mmap.ACCESS_READ) as blob:
        forbidden = ("WebView2Loader.dll", "CreateCoreWebView2EnvironmentWithOptions",
                     "APPROVED_PAGES_PREVIEW_BUTTONS", "M1_VISUAL_BUNDLE_ONLY__NOT_AUDIO_READY")
        for token in forbidden:
            if any(blob.find(token.encode(codec)) >= 0 for codec in ("ascii", "utf-16-le")):
                raise ValueError("legacy browser binary marker is present: " + token)
        for token in (b"NATIVE_MIXER_PRIMARY_FAILED", b"AUDIO_GLITCH_WINDOW"):
            if blob.find(token) < 0:
                raise ValueError("native startup/diagnostics marker not present")
        evidence = {}
        for asset in assets:
            data = asset.read_bytes()
            if not data or blob.find(data) < 0:
                raise ValueError("exact native art bytes absent: " + str(asset))
            evidence[asset.as_posix()] = hashlib.sha256(data).hexdigest()
        return {"exeSha256": hashlib.sha256(blob).hexdigest(), "artwork": evidence,
                "legacyBrowserMarkersAbsent": True, "nativeCompilerFlags": sorted(needed)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--exe", type=Path, required=True)
    args = parser.parse_args()
    print(json.dumps(check(args.build_dir, args.exe), sort_keys=True))


if __name__ == "__main__":
    main()
