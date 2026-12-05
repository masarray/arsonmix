#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Test exact source, the two branded real cores, and isolated SonKu bytes.

No Windows/ASIO claims. Optionally export matched-source float PCM (48k stereo)
before audition-level matching. This never writes acoustic source files.
"""
from __future__ import annotations
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from immersib_p102_geometry_cache_probe import MACROS, ROOT

HEADER = ROOT / "engine/builtin_fx/immersib_audition/ImmerSIBNaturalBalanceField.h"
FIELD = ["-DARMIX_IMMERSIB_NATURAL_BALANCE_FIELD=1", "-include", str(HEADER)]
PRODUCT = "tools/immersib_p0_product_pcm.cpp"
TEST = "tests/immersib_natural_balance_candidate_test.cpp"
OPTIONS = ["-std=c++20", "-O2", "-Wall", "-Wextra", "-Werror", "-pedantic",
           *("-D" + m + "=1" for m in MACROS)]

def run(*argv):
    return subprocess.run(argv, cwd=ROOT, check=True, text=True, timeout=120)

def build(src, exe, *, field=False):
    run(os.environ.get("CXX", "g++"), *OPTIONS, *(FIELD if field else ()), src, "-o", str(exe))

def probe_shared_c_force_include(zone):
    """Visual Studio's target-wide /FI may also be applied to plain JUCE C."""
    source = zone / "juce_c_force_include_probe.c"
    source.write_text(
        "#include <stddef.h>\n"
        "#if defined(__cplusplus) || defined(FixedPaMusicalEq)\n"
        '#error Unexpected C++ candidate or leaked alias\n'
        "#endif\n"
        "int armixCProbe(void) { return sizeof(size_t) != 0; }\n", encoding="utf-8")
    for candidate in ([], ["-DARMIX_IMMERSIB_NATURAL_BALANCE_FIELD=1",
                           "-DARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH=1"]):
        run(os.environ.get("CC", "cc"), "-x", "c", "-std=c11",
            "-Wall", "-Wextra", "-Werror", "-pedantic", *candidate,
            "-include", str(HEADER), "-fsyntax-only", str(source))
    print("IMMERSIB_FIELD_RAW_C_FORCE_INCLUDE_PASS with and without FIELD definitions")


def probe_cmake_seam(zone):
    """Exercise actual guard text with synthetic configure metadata (no MSVC here)."""
    import re
    s = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    seam = re.search(r"set\(_armix_immersib_balance_default OFF\).*?\nunset\(_armix_immersib_balance_default\)", s, re.S)
    if not seam:
        raise ValueError("Missing scope guard")
    template = """cmake_minimum_required(VERSION 3.22)
project(Probe LANGUAGES NONE)
set(WIN32 TRUE)
set(MSVC TRUE)
set(CMAKE_SIZEOF_VOID_P 8)
set(ARMIX_APP_VERSION 0.5.0-dev+g12345678)
set(ARMIX_IMMERSIB_RELEASE_CANDIDATE ON)
set(ARMIX_IMMERSIB_MUSICAL_EQ_RESEARCH ON)
function(target_compile_options)
endfunction()
function(target_compile_definitions)
endfunction()
function(target_sources)
endfunction()
function(target_link_options)
endfunction()
"""
    cases = [
        ("field", "true", (), True, True),
        ("ordinary", "", (), True, False),
        ("fat", "true", ("BUILD_TESTING=ON",), False, False),
        ("release", "true", ("ARMIX_RELEASE_TAG=v0.5.0-beta.1",), False, False),
        ("private-rc", "true", ("ARMIX_M9_PRIVATE_RC=ON",), False, False),
        ("outside", "", ("ARMIX_IMMERSIB_NATURAL_BALANCE_FIELD=ON",), False, False),
    ]
    src = zone / "configure-probe"
    src.mkdir()
    (src / "CMakeLists.txt").write_text(template + seam[0] + "\n", encoding="utf-8")
    for name, field, settings, ok, on in cases:
        p = subprocess.run(
            ["cmake", "-S", str(src), "-B", str(zone / name), *("-D" + x for x in settings)],
            cwd=ROOT, text=True, capture_output=True, timeout=30,
            env=dict(os.environ, FIELD_PREVIEW=field))
        if (p.returncode == 0) != ok or ("NATURAL_BALANCE_PRIVATE_FIELD_AUDITION_V1" in p.stdout) != on:
            raise ValueError((name, p.returncode, p.stdout, p.stderr))
        if not ok and "FIELD-only audition" not in p.stderr:
            raise ValueError((name, p.stderr))
    print("IMMERSIB_FIELD_CONFIG_SCOPE_PASS six synthetic configure metadata cases")

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--export", type=Path, help="directory for two 48k interleaved float PCM audition clips")
    args = parser.parse_args()
    run("python3", "scripts/verify_immersib_approved_pcm_sources.py")
    with tempfile.TemporaryDirectory(prefix="immersib-balance-") as d:
        tmp = Path(d)
        probe_shared_c_force_include(tmp)
        probe_cmake_seam(tmp)
        late = tmp / "late.cpp"
        late.write_text(
            f'#include "{ROOT / "engine/builtin_fx/sonku/SonKuSpatialCore.h"}"\n'
            f'#include "{HEADER}"\n', encoding="utf-8")
        bad = subprocess.run(
            [os.environ.get("CXX", "g++"), *OPTIONS, "-DARMIX_IMMERSIB_NATURAL_BALANCE_FIELD=1",
             "-fsyntax-only", str(late)], capture_output=True, text=True, timeout=120)
        if bad.returncode == 0 or "BEFORE the spatial core" not in bad.stderr:
            raise ValueError("Wrong/late field include did not fail closed")
        for field in (False, True):
            variant = "field" if field else "approved"
            build(TEST, tmp / f"{variant}-gate", field=field)
            extra = []
            if field and args.export is not None:
                args.export.mkdir(parents=True, exist_ok=True)
                extra = [str(args.export.resolve() / name) for name in ("P102.3.f32", "NaturalBalance.f32")]
            run(str(tmp / f"{variant}-gate"), *extra)
            build(PRODUCT, tmp / f"{variant}-product", field=field)
            run(str(tmp / f"{variant}-product"), str(tmp / f"{variant}.f32"))
        old, new = [(tmp / f"{mode}.f32").read_bytes() for mode in ("approved", "field")]
        # Probe writes 128 stereo float32 frames per product, interleaved
        # at block granularity (ordinary SonKu, then branded ImmerSIB).
        size = 128 * 2 * 4
        if len(old) != len(new) or len(old) != 2 * 3 * 96 * 2 * size:
            raise ValueError("unexpected two-product PCM shape")
        total = 0
        for i in range(0, len(old), 2 * size):
            middle = i + size
            if old[i:middle] != new[i:middle]:
                raise ValueError("ordinary SonKu changed")
            if old[middle:middle+size] != new[middle:middle+size]:
                total += 1
        if total <= 0:
            raise ValueError("audition EQ not in real ImmerSIB output")
        print(f"IMMERSIB_FIELD_AUDITION_PASS SonKuExact={len(old)//2} ImmerSIBChangedBlocks={total}")
if __name__ == "__main__":
    main()
