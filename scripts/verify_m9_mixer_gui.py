#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Verify that M9's assembled mixer matches the owner-tested FIELD GUI."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "d25ac4856387c819454c7d83ec05dd455aae9821"
TEXT = {".html", ".css", ".js", ".svg", ".txt"}
# Only these generated icons can vary with the platform's zlib. Verify their
# raw bytes against the current bundle manifest, and lock their paths.
RESERIALIZED_ICONS = {
    "assets/favicon.ico", "assets/favicon-16x16.png", "assets/favicon-32x32.png",
}


def gui_resource_checks(bundle):
    bundle = Path(bundle).resolve()
    manifest = json.loads((bundle / "approved-gui-manifest.json").read_text("utf-8"))
    if (manifest["schema"] != "arsonmix.approved-native-pages-bundle.v2" or
            manifest["authoritativePagesRoute"] != "/preview/"):
        raise ValueError("unexpected native mixer GUI manifest")
    checks = {}
    for row in manifest["files"]:
        rel = row["path"]
        if (not isinstance(rel, str) or not re.fullmatch(r"[a-zA-Z0-9_.\-/]+", rel)
                or any(part in ("", ".", "..") for part in rel.split("/"))
                or rel in checks):
            raise ValueError("unsafe or repeated mixer GUI resource")
        source = bundle / rel
        if not source.resolve().is_relative_to(bundle) or source.is_symlink():
            raise ValueError("mixer GUI resource escapes bundle")
        data = source.read_bytes()
        if hashlib.sha256(data).hexdigest() != row["sha256"]:
            raise ValueError("mixer GUI manifest checksum mismatch: " + rel)
        if source.suffix in TEXT:
            data = data.replace(b"\r\n", b"\n")
        checks[rel] = "generated-icon" if rel in RESERIALIZED_ICONS else hashlib.sha256(data).hexdigest()
    actual = {path.relative_to(bundle).as_posix() for path in (bundle / "assets").rglob("*")
              if not path.is_dir()} | {"index.html", "fx-window.html", "player-window.html"}
    if set(checks) != actual or not RESERIALIZED_ICONS <= actual:
        raise ValueError("mixer GUI resource inventory differs from the assembled app")
    return checks


def summarize(checks):
    canonical = json.dumps(checks, sort_keys=True, separators=(",", ":")).encode()
    return {"resources": len(checks), "sha256": hashlib.sha256(canonical).hexdigest()}


def verify_same_runner_reference(reference_source, actual, expected_count):
    checkout = Path(reference_source).resolve()
    git = ["git", "-C", str(checkout)]
    head = subprocess.check_output([*git, "rev-parse", "HEAD"], text=True, timeout=30).strip()
    status = subprocess.check_output(
        [*git, "status", "--porcelain", "--untracked-files=all"], text=True, timeout=30)
    if head != BASELINE or status or checkout == ROOT:
        raise ValueError(f"M9 GUI reference must be a separate clean checkout of {BASELINE}")
    # Generate both bundles with the same OS and Python. Compare every
    # resource, not a Windows candidate against a Linux-produced byte lock.
    with TemporaryDirectory(prefix="arsonmix-m9-reference-") as temp:
        generated = Path(temp) / "gui"
        subprocess.run([sys.executable, str(checkout / "scripts/build_approved_native_gui.py"),
                        "--out", str(generated)], cwd=checkout, check=True, timeout=120,
                       env={**os.environ, "PYTHONDONTWRITEBYTECODE": "1"})
        baseline = gui_resource_checks(generated)
    if len(baseline) != expected_count:
        raise ValueError("M9 FIELD GUI reference resource inventory is incomplete")
    differences = sorted(path for path in actual.keys() | baseline.keys()
                         if actual.get(path) != baseline.get(path))
    if differences:
        raise ValueError(f"M9 GUI differs from same-runner FIELD reference ({len(differences)} paths): "
                         + ", ".join(differences[:16]))
    return summarize(actual)


def verify_m9_mixer_gui(bundle, reference_source=None):
    reviewed = json.loads((ROOT / "config/m9-approved-mixer-gui.json").read_text("utf-8"))
    actual = gui_resource_checks(bundle)
    if reviewed.get("ownerFieldSource") != BASELINE:
        raise ValueError("Invalid pinned M9 GUI baseline source")
    if reference_source is not None:
        return verify_same_runner_reference(reference_source, actual, reviewed["resources"])
    if sys.platform == "win32":
        raise ValueError("Windows M9 GUI qualification requires the same-runner FIELD checkout")
    observed = summarize(actual)
    if reviewed != {"ownerFieldSource": BASELINE, **observed}:
        raise ValueError(f"M9 mixer GUI does not match owner-tested {BASELINE[:7]}: {observed}")
    return observed


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bundle", type=Path)
    parser.add_argument("--reference-source", type=Path)
    args = parser.parse_args()
    try:
        result = verify_m9_mixer_gui(args.bundle, args.reference_source)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        parser.exit(1, f"M9 GUI BLOCKED: {error}\n")
    print("M9_GUI_FIELD_PARITY_PASS", BASELINE, result["resources"], result["sha256"])


if __name__ == "__main__":
    main()
