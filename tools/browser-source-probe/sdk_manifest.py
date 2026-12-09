# SPDX-License-Identifier: AGPL-3.0-only
"""Record and verify transferred CEF SDK files without Windows tar extraction."""
import argparse
import hashlib
import json
from pathlib import Path


def fingerprint(root: Path) -> dict:
    files = {}
    if not root.is_dir() or root.is_symlink():
        raise ValueError("SDK root is not a normal directory")
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise ValueError(f"Unexpected SDK symlink: {path}")
        if path.is_file():
            with path.open("rb") as stream:
                files[path.relative_to(root).as_posix()] = hashlib.file_digest(stream, "sha256").hexdigest()
    for required in ("Release/bootstrap.exe", "Release/libcef.dll", "include/cef_app.h", "cmake/FindCEF.cmake"):
        if required not in files:
            raise ValueError(f"Incomplete SDK: {required}")
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=("write", "verify"))
    parser.add_argument("sdk", type=Path)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args()
    observed = fingerprint(args.sdk)
    if args.mode == "write":
        args.manifest.write_text(json.dumps(observed, sort_keys=True) + "\n", encoding="utf-8")
    else:
        expected = json.loads(args.manifest.read_text(encoding="utf-8"))
        if not isinstance(expected, dict):
            raise SystemExit("Malformed SDK transport manifest")
        if expected != observed:
            missing = sorted(expected.keys() - observed.keys())
            extra = sorted(observed.keys() - expected.keys())
            changed = sorted(key for key in expected.keys() & observed.keys() if expected[key] != observed[key])
            raise SystemExit(
                f"CEF SDK mismatch: missing={len(missing)} {missing[:5]}; "
                f"extra={len(extra)} {extra[:5]}; changed={len(changed)} {changed[:5]}"
            )
    print(f"CEF SDK {args.mode}: {len(observed)} files", flush=True)


if __name__ == "__main__":
    main()
