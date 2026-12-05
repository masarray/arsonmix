#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Bind a private prepared bundle to the official, exact-SHA publisher."""
import argparse
import json
import re
import shutil
import stat
import zipfile
from pathlib import Path

from release_trust_manifest import SHA, file_hash, calculate, layout, M9_BETA, TAG, HEX

REPO = "masarray/arsonmix"
WORKFLOW = ".github/workflows/alpha-preview-publish.yml"
SCHEMA = "arsonmix.release-escrow.v1"
MAX_TOTAL = 512 * 1024 * 1024
RECEIPT = "candidate-receipt.json"
ENVELOPE = "candidate.cms"
FILE = "candidate.zip"


def load(path, max_size=1024 * 1024):
    path = Path(path)
    if path.stat().st_size > max_size:
        raise ValueError("Escrow metadata too large")
    def unique(items):
        out = dict(items)
        if len(out) != len(items):
            raise ValueError("Duplicate escrow metadata key")
        return out
    return json.loads(path.read_text("utf-8-sig"), object_pairs_hook=unique)


def admitted_tag(tag):
    return tag == M9_BETA or TAG.fullmatch(tag) is not None


def validate_preparation_run(run, tag, sha, run_id):
    expected_title = f"ArSonMix protected release prepare {tag} {sha}"
    expected_ref = f"refs/heads/releases/alpha/{tag}"
    if (not admitted_tag(tag) or not SHA.fullmatch(sha) or type(run_id) is not int or run_id < 1 or
        run.get("id") != run_id or run.get("status") != "completed" or
        run.get("conclusion") != "success" or run.get("event") != "workflow_dispatch" or
        run.get("display_title") != expected_title or run.get("head_sha") != sha or
        run.get("head_branch") != expected_ref.removeprefix("refs/heads/") or
        run.get("path") not in (WORKFLOW, f"{WORKFLOW}@{expected_ref}") or
        run.get("repository", {}).get("full_name") != REPO or
        run.get("head_repository", {}).get("full_name") != REPO):
        raise ValueError("Preparation run is not the successful exact protected owner build")


def write_receipt(root, payload, tag, sha, run_id):
    if not admitted_tag(tag) or not SHA.fullmatch(sha) or type(run_id) is not int or run_id < 1:
        raise ValueError("Prepare requires a currently admitted exact Windows tag")
    manifest = calculate(root, "windows", tag, sha, existing=True)
    if load(root / "RELEASE_TRUST-windows.json") != manifest:
        raise ValueError("Prepared assets differ from release manifest")
    return {"schema": SCHEMA, "repository": REPO, "tag": tag, "sourceCommit": sha,
            "runId": run_id, "zipSha256": file_hash(payload)}


def verify_receipt(receipt, payload, tag, sha, run_id):
    expected = {"schema": SCHEMA, "repository": REPO, "tag": tag, "sourceCommit": sha,
                "runId": run_id}
    if (not admitted_tag(tag) or not SHA.fullmatch(sha) or type(run_id) is not int or run_id < 1 or
        set(receipt) != expected.keys() | {"zipSha256"} or
        type(receipt.get("runId")) is not int or
        any(receipt.get(k) != v for k, v in expected.items()) or
        not HEX.fullmatch(receipt.get("zipSha256", "")) or
        payload.stat().st_size > MAX_TOTAL or file_hash(payload) != receipt["zipSha256"]):
        raise ValueError("Prepared package does not match the attested receipt")


def extract(payload, dest, tag):
    b, m, checksums = layout("windows", tag)
    expected = set(b + m + [checksums, "RELEASE_TRUST-windows.json"])
    with zipfile.ZipFile(payload) as z:
        entries = z.infolist()
        if (len(entries) != len(expected) or {i.filename for i in entries} != expected or
            sum(i.file_size for i in entries) > MAX_TOTAL or
            any(i.is_dir() or i.file_size == 0 or stat.S_ISLNK(i.external_attr >> 16) for i in entries)):
            raise ValueError("Unexpected or unsafe prepared asset inventory")
        dest.mkdir(mode=0o700, exist_ok=False)
        for info in entries:
            with z.open(info) as src, (dest / info.filename).open("xb") as dst:
                shutil.copyfileobj(src, dst, 1024 * 1024)


def main():
    p = argparse.ArgumentParser()
    p.add_argument("mode", choices=("check-run", "receipt", "extract"))
    p.add_argument("--tag", required=True)
    p.add_argument("--sha", required=True)
    p.add_argument("--run-id", required=True, type=int)
    p.add_argument("--path", required=True, type=Path)
    p.add_argument("--payload", type=Path)
    p.add_argument("--output", type=Path)
    a = p.parse_args()
    if a.mode == "check-run":
        validate_preparation_run(load(a.path), a.tag, a.sha, a.run_id)
    elif a.mode == "receipt":
        result = write_receipt(a.path, a.payload, a.tag, a.sha, a.run_id)
        with a.output.open("x", encoding="utf-8") as f:
            json.dump(result, f, sort_keys=True)
    else:
        verify_receipt(load(a.path), a.payload, a.tag, a.sha, a.run_id)
        extract(a.payload, a.output, a.tag)
    print("CANDIDATE_ESCROW_" + a.mode.upper().replace("-", "_") + "_PASS")


if __name__ == "__main__":
    main()
