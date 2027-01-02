#!/usr/bin/env python3
"""Bounded, non-build audit of native Brave/CEF integration prerequisites.

Reads a verified source snapshot, or explicitly downloads only the pinned files.
Never runs upstream code, mutates a checkout, installs software, or builds Chromium.
A passing report establishes sampled patch compatibility, NOT a native port.
"""
from __future__ import annotations

import argparse
import ast
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shlex
import shutil
import subprocess
import tempfile
import urllib.request

HERE = Path(__file__).resolve().parent
LOCK = HERE / "native-port-sources.json"
REPOSITORIES = {
    "brave": "brave/brave-core",
    "cef": "chromiumembedded/cef",
    "chromium_brave": "chromium/chromium",
    "chromium_cef": "chromium/chromium",
}
MAX_FILE = 256 * 1024
MAX_TOTAL = 4 * 1024 * 1024
GIB = 1024**3
# Conservative Windows build-host floor from CEF's pinned quick-start.
MIN_DISK = 150 * GIB
MIN_RAM = 16 * GIB


def safe_path(value):
    p = PurePosixPath(value)
    if (
        not isinstance(value, str) or not value or p.is_absolute()
        or "\\" in value or ":" in value or ".." in p.parts
        or str(p) != value or value == "."
    ):
        raise ValueError("Unsafe source path")
    return p


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def git_blob(data):
    return hashlib.sha1(b"blob " + str(len(data)).encode() + b"\0" + data).hexdigest()


def read_lock(path=LOCK):
    lock = json.loads(path.read_text(encoding="utf-8"))
    if lock.get("schema") != 1 or set(lock["repositories"]) != set(REPOSITORIES):
        raise ValueError("Unexpected source-lock schema/repositories")
    for key, repo in lock["repositories"].items():
        if repo["repository"] != REPOSITORIES[key] or not re.fullmatch(
            r"[0-9a-f]{40}", repo["revision"]
        ):
            raise ValueError("Unpinned upstream revision")
    seen = set()
    total = 0
    for row in lock["sources"]:
        ident = row["repo"], str(safe_path(row["path"]))
        if ident[0] not in REPOSITORIES or ident in seen:
            raise ValueError("Duplicate or unknown source")
        seen.add(ident)
        size = row["bytes"]
        if type(size) is not int or not 0 < size <= MAX_FILE:
            raise ValueError("Invalid source size")
        if not re.fullmatch(r"[0-9a-f]{64}", row["sha256"]) or not re.fullmatch(
            r"[0-9a-f]{40}", row["git_blob_sha1"]
        ):
            raise ValueError("Missing source digests")
        total += size
    if total > MAX_TOTAL or len(seen) > 256:
        raise ValueError("Source lock exceeds bounded audit budget")
    return lock


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise ValueError("Unexpected redirect for pinned raw source")


def verify_bytes(row, data):
    if (
        len(data) != row["bytes"]
        or sha256(data) != row["sha256"]
        or git_blob(data) != row["git_blob_sha1"]
    ):
        raise ValueError(f"Source integrity mismatch: {row['repo']}/{row['path']}")
    return data


def read_one(row, lock, snapshot):
    path = safe_path(row["path"])
    if snapshot is not None:
        source = snapshot / row["repo"] / Path(*path.parts)
        resolved = source.resolve(strict=True)
        if not resolved.is_relative_to(snapshot.resolve()):
            raise ValueError("Snapshot path escapes root")
        with resolved.open("rb") as f:
            data = f.read(row["bytes"] + 1)
    else:
        repo = lock["repositories"][row["repo"]]
        url = f"https://raw.githubusercontent.com/{repo['repository']}/{repo['revision']}/{path}"
        request = urllib.request.Request(url, headers={"User-Agent": "ArSonMix-native-port-audit/1"})
        with urllib.request.build_opener(NoRedirect()).open(request, timeout=20) as f:
            data = f.read(row["bytes"] + 1)
    return verify_bytes(row, data)


def read_sources(lock, snapshot):
    # Modest fixed concurrency; no source clone or blob execution.
    rows = lock["sources"]
    def load(row):
        return (row["repo"], row["path"]), read_one(row, lock, snapshot)
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as pool:
        return dict(pool.map(load, rows))


def patch_targets(data, prefix=""):
    targets = set()
    for line in data.decode("utf-8").splitlines():
        if not line.startswith("diff --git "):
            continue
        parts = shlex.split(line)
        if len(parts) != 4:
            raise ValueError("Unrecognized diff path header")
        prefixed = parts[2].startswith("a/") and parts[3].startswith("b/")
        for name in parts[2:4]:
            path = str(safe_path(name[2:] if prefixed else name))
            targets.add(str(safe_path(prefix + "/" + path)) if prefix else path)
    if not targets:
        raise ValueError("Patch lacks recognized diff targets")
    return targets


def cef_patch_overlap(sources, targets):
    config = sources["cef", "patch/patch.cfg"].decode("utf-8")
    # Literal parsing only: we do not exec CEF's Python patch configuration.
    assignments = [
        stmt.value for stmt in ast.parse(config).body
        if isinstance(stmt, ast.Assign) and any(
            isinstance(t, ast.Name) and t.id == "patches" for t in stmt.targets
        )
    ]
    if len(assignments) != 1:
        raise ValueError("CEF patch configuration is ambiguous")
    inventory = ast.literal_eval(assignments[0])
    expected = set()
    overlaps = []
    for entry in inventory:
        if set(entry) - {"name", "path", "condition"}:
            raise ValueError("Unknown CEF patch configuration key")
        name = entry["name"]
        if not re.fullmatch(r"[A-Za-z0-9_.-]+", name):
            raise ValueError("Unexpected CEF patch name")
        path = "patch/patches/" + name + ".patch"
        if path in expected:
            raise ValueError("Duplicate CEF patch")
        expected.add(path)
        overlap = targets & patch_targets(sources["cef", path], entry.get("path", ""))
        if overlap:
            overlaps.append({"patch": name, "targets": sorted(overlap)})
    actual = {path for repo, path in sources if repo == "cef" and path.startswith("patch/patches/")}
    if actual != expected:
        raise ValueError("CEF patch coverage is incomplete")
    return {"configured_patches": len(expected), "direct_target_overlaps": overlaps}


def patch_probe(probe, sources):
    path = str(safe_path(probe["target"]))
    patch = sources["brave", probe["patch"]]
    if patch_targets(patch) != {path}:
        raise ValueError("Unexpected Brave patch target: " + probe["patch"])
    hashes = re.findall(rb"^index ([0-9a-f]{40})\.\.([0-9a-f]{40}) ", patch, re.M)
    if len(hashes) != 1 or [h.decode() for h in hashes[0]] != [probe["old"], probe["new"]]:
        raise ValueError("Brave patch pre/postimage differs from lock")
    outcomes = {}
    for repo in ("chromium_brave", "chromium_cef"):
        original = sources[repo, path]
        source_hash = git_blob(original)
        # Only temporary copies: no changes to the downloaded inputs or repository.
        with tempfile.TemporaryDirectory(prefix="armix-brave-probe-") as folder:
            root = Path(folder)
            target = root / Path(*safe_path(path).parts)
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(original)
            patchfile = root / "probe.patch"
            patchfile.write_bytes(patch)
            check = subprocess.run(
                ["git", "apply", "--check", "--whitespace=nowarn", str(patchfile)],
                cwd=root, capture_output=True, text=True, timeout=10,
            )
            moved = False
            result_hash = None
            if check.returncode == 0:
                apply = subprocess.run(
                    ["git", "apply", "--whitespace=nowarn", str(patchfile)],
                    cwd=root, capture_output=True, text=True, timeout=10,
                )
                moved = apply.returncode == 0
                if moved:
                    result_hash = git_blob(target.read_bytes())
            outcomes[repo] = {
                "preimage_matches": source_hash == probe["old"],
                "apply_check": check.returncode == 0,
                "applied": moved,
                "postimage_matches": result_hash == probe["new"],
            }
    return {"patch": probe["patch"], "target": path, "revisions": outcomes}


def versions(lock, sources):
    brave = json.loads(sources["brave", "package.json"])
    actual = brave["config"]["projects"]["chrome"]["tag"]
    # CEF file is a literal Python dict; do not evaluate code.
    compat = ast.literal_eval(sources["cef", "CHROMIUM_BUILD_COMPATIBILITY.txt"].decode())
    cef = compat["chromium_checkout"].removeprefix("refs/tags/")
    if (actual, cef) != tuple(
        lock["repositories"][key]["version"] for key in ("chromium_brave", "chromium_cef")
    ):
        raise ValueError("Chromium source version differs from upstream pins")
    return {"brave_release": brave["version"], "brave_chromium": actual, "cef_chromium": cef,
            "same_chromium_revision": actual == cef}


def memory_bytes():
    if platform.system() == "Windows":
        import ctypes
        class Memory(ctypes.Structure):
            _fields_ = [("length", ctypes.c_ulong), ("load", ctypes.c_ulong)] + [
                (name, ctypes.c_ulonglong) for name in (
                    "total_phys", "avail_phys", "total_page_file", "avail_page_file",
                    "total_virtual", "avail_virtual", "avail_extended_virtual"
                )
            ]
        state = Memory()
        state.length = ctypes.sizeof(state)
        if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(state)):
            return None
        return state.total_phys
    try:
        return os.sysconf("SC_PHYS_PAGES") * os.sysconf("SC_PAGE_SIZE")
    except (AttributeError, ValueError, OSError):
        return None


def host_status(build_dir):
    ram = memory_bytes()
    disk = shutil.disk_usage(build_dir).free
    system = platform.system()
    machine = platform.machine().lower()
    tool_names = ("git", "gclient", "gn", "ninja", "cl")
    tools = {name: shutil.which(name) is not None for name in tool_names}
    reasons = []
    if system != "Windows" or machine not in ("amd64", "x86_64"):
        reasons.append("Windows x64 native host not available")
    if ram is None or ram < MIN_RAM:
        reasons.append("RAM below the conservative 16 GiB floor or unavailable")
    if disk < MIN_DISK:
        reasons.append("Free disk below the conservative 150 GiB floor")
    if not all(tools.values()):
        reasons.append("Depot tools/GN/Ninja/MSVC not all on PATH")
    return {"system": system, "machine": machine, "logical_cpus": os.cpu_count(),
            "ram_bytes": ram, "free_disk_bytes": disk, "tools_on_path": tools,
            "minimum_capacity_met": not reasons, "host_blockers": reasons}


def audit(lock, sources, build_dir):
    ver = versions(lock, sources)
    targets = {p["target"] for p in lock["patch_probes"]}
    if len(targets) != len(lock["patch_probes"]) or not targets:
        raise ValueError("Missing or duplicate native patch probes")
    cef = cef_patch_overlap(sources, targets)
    results = [patch_probe(p, sources) for p in lock["patch_probes"]]
    passed = not cef["direct_target_overlaps"] and all(
        all(details.values()) for item in results for details in item["revisions"].values()
    )
    return {
        "schema": 1,
        "source_integrity_verified": len(sources),
        "versions": ver,
        "cef_patch_inventory": cef,
        "patch_probes": results,
        "representative_patch_checks_pass": passed,
        "host": host_status(build_dir),
        "native_port_compiled": False,
        "native_shields_parity_qualified": False,
        "not_proven": [
            "complete Brave Chromium patch set and chromium_src/GN dependency integration",
            "native compile/link, generated Mojo, sandbox and BRAVE_WEBCOMPAT_* policy readback",
            "CEF broker viewport + single PCM capture and no second direct audio output",
            "actual Brave UI feature parity and live site/browser playback",
        ],
    }


def main():
    p = argparse.ArgumentParser(description=__doc__)
    choice = p.add_mutually_exclusive_group(required=True)
    choice.add_argument("--snapshot", type=Path, help="already downloaded repo-key/path files")
    choice.add_argument("--fetch-pinned", action="store_true", help="read only exact raw source files; no clones/build")
    p.add_argument("--build-dir", type=Path, default=Path.cwd(),
                   help="existing directory on proposed native host, for free-space check")
    args = p.parse_args()
    try:
        lock = read_lock()
        result = audit(lock, read_sources(lock, args.snapshot), args.build_dir)
    except (OSError, ValueError, KeyError, TypeError, subprocess.SubprocessError) as error:
        p.exit(2, f"Native port preflight failed: {error}\n")
    print(json.dumps(result, indent=2))
    return 0 if result["representative_patch_checks_pass"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
