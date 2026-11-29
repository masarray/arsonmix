#!/usr/bin/env python3
"""Promote only the single qualified static /preview/; never native binaries.

The pin is reviewed on protected main. Both public hosts use this same helper.
All other public files continue to come from the ordinary main build.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
PIN = ROOT / "config/approved_gui_promotion.json"
REPO = "masarray/arsonmix"
API = "https://api.github.com/repos/" + REPO
FULL_JOB = "Full Chromium /preview/ visual and interaction qualification"
SHA = re.compile(r"[0-9a-f]{40}")
# Before the candidate is merged, refuse to mask unrelated main source changes.
DEPLOY_ONLY = {
    ".github/workflows/pages-publish.yml",
    "config/approved_gui_promotion.json",
    "scripts/promote_approved_gui.py",
    "scripts/build_cloudflare_pages.py",
    "scripts/tests/test_approved_gui_promotion.py",
    "tests/ci_workflow_efficiency_test.mjs",
    "docs/CLOUDFLARE_PAGES_BUILD.md",
}


def require(ok, reason):
    if not ok:
        raise RuntimeError("APPROVED_GUI_PROMOTION: " + reason)


def validate_pin(pin):
    require(isinstance(pin, dict) and set(pin) == {
        "schema", "base_sha", "source_sha", "source_branch", "ui_run_id",
        "wire_sha256", "css_sha256_16"}, "invalid pin schema")
    require(type(pin["schema"]) is int and pin["schema"] == 1, "invalid schema")
    require(all(isinstance(pin[k], str) and SHA.fullmatch(pin[k])
                for k in ("base_sha", "source_sha")), "invalid source/base SHA")
    require(pin["base_sha"] != pin["source_sha"], "source equals base")
    require(isinstance(pin["source_branch"], str) and
            re.fullmatch(r"[A-Za-z0-9_./-]+", pin["source_branch"]) and
            ".." not in pin["source_branch"], "invalid branch")
    require(type(pin["ui_run_id"]) is int and pin["ui_run_id"] > 0, "invalid run ID")
    for k, n in (("wire_sha256", 64), ("css_sha256_16", 16)):
        require(isinstance(pin[k], str) and re.fullmatch(r"[0-9a-f]{%d}" % n, pin[k]),
                "invalid " + k)
    return pin


def api(path):
    headers = {"Accept": "application/vnd.github+json",
               "User-Agent": "ArSonMix-ApprovedGuiPromotion/1",
               "X-GitHub-Api-Version": "2022-11-28"}
    token = os.environ.get("GITHUB_TOKEN")
    if token:
        headers["Authorization"] = "Bearer " + token
    with urllib.request.urlopen(urllib.request.Request(API + path, headers=headers),
                                timeout=30) as response:
        return json.load(response)


def verify_ui(pin, run, jobs):
    require(run.get("id") == pin["ui_run_id"] and
            run.get("head_sha") == pin["source_sha"] and
            run.get("head_branch") == pin["source_branch"] and
            (run.get("head_repository") or {}).get("full_name") == REPO and
            run.get("path", "").split("@", 1)[0] == ".github/workflows/ui-smoke.yml" and
            run.get("event") == "workflow_dispatch" and
            run.get("status") == "completed" and run.get("conclusion") == "success",
            "exact full Chromium run not qualified")
    require(isinstance(jobs, list), "invalid job readback")
    matches = [j for j in jobs if j.get("name") == FULL_JOB]
    require(len(matches) == 1 and matches[0].get("status") == "completed" and
            matches[0].get("conclusion") == "success", "full Chromium job not qualified")


def already_integrated(pin, current, compare):
    require(compare.get("base_commit", {}).get("sha") == pin["source_sha"],
            "compare base mismatch")
    if compare.get("merge_base_commit", {}).get("sha") == pin["source_sha"]:
        require(compare.get("behind_by") == 0, "inconsistent ancestry")
        return True
    return current == pin["source_sha"]


def verify_base_delta(paths):
    require(all(p in DEPLOY_ONLY or p == "README.md" or p.startswith("docs/")
                for p in paths), "main source changed since reviewed base; reconcile pin")


def verify_manifest(pin, manifest):
    require(manifest.get("sha") == pin["source_sha"] and
            manifest.get("branch") == pin["source_branch"] and
            manifest.get("canonical_url") == "/preview/" and
            manifest.get("kind") == "APPROVED_SINGLE_GUI" and
            manifest.get("live_audio") is False and
            manifest.get("wire_source_sha256") == pin["wire_sha256"] and
            (manifest.get("css_compilation") or {}).get("runtimeBundleCssSHA256")
            == pin["css_sha256_16"], "candidate manifest differs from reviewed GUI")


def git(cwd, *args):
    return subprocess.check_output(["git", *args], cwd=cwd, text=True).strip()


def child_env():
    # The candidate assembler requires no credentials. Do not pass GitHub or
    # Cloudflare secrets, tokens, or runner output/control-file locations.
    keys = ("PATH", "HOME", "USERPROFILE", "SYSTEMROOT", "SystemRoot", "TEMP",
            "TMP", "TMPDIR", "LANG", "LC_ALL", "ARSONMIX_PUBLIC_URL")
    return {key: os.environ[key] for key in keys if key in os.environ}


def promote(out, main_sha, branch):
    if branch != "main" or not PIN.is_file():
        print("APPROVED_GUI_PROMOTION_SKIP: non-production or no pin")
        return
    require(SHA.fullmatch(main_sha) is not None and
            git(ROOT, "rev-parse", "HEAD") == main_sha, "main checkout mismatch")
    pin = validate_pin(json.loads(PIN.read_text(encoding="utf-8")))
    if main_sha == pin["source_sha"]:
        return
    comparison = api("/compare/" + pin["source_sha"] + "..." + main_sha + "?per_page=1")
    if already_integrated(pin, main_sha, comparison):
        print("APPROVED_GUI_PROMOTION_SKIP: source already in main")
        return
    # A public, exact immutable fetch avoids executing a mutable branch.
    # git diff only needs the two trees, even on a shallow Pages checkout.
    subprocess.run(["git", "fetch", "--no-tags", "--depth=1",
                    "https://github.com/" + REPO + ".git", pin["base_sha"]],
                   cwd=ROOT, env=child_env(), check=True)
    verify_base_delta(git(ROOT, "diff", "--name-only", pin["base_sha"],
                          main_sha, "--").splitlines())
    run_path = "/actions/runs/" + str(pin["ui_run_id"])
    verify_ui(pin, api(run_path), api(run_path + "/jobs?per_page=100")["jobs"])
    with tempfile.TemporaryDirectory(prefix="armix-approved-gui-") as td:
        source = Path(td) / "source"
        source.mkdir()
        subprocess.run(["git", "init", "-q"], cwd=source, env=child_env(), check=True)
        subprocess.run(["git", "fetch", "--no-tags", "--depth=1",
                        "https://github.com/" + REPO + ".git", pin["source_sha"]],
                       cwd=source, env=child_env(), check=True)
        subprocess.run(["git", "checkout", "--detach", "FETCH_HEAD"],
                       cwd=source, env=child_env(), check=True)
        require(git(source, "rev-parse", "HEAD") == pin["source_sha"], "source checkout mismatch")
        dist = Path(td) / "dist"
        env = child_env()
        for args in (["scripts/build_pages.py", "--out", str(dist), "--sha",
                      pin["source_sha"], "--branch", pin["source_branch"]],
                     ["tests/single_preview_publication_contract_test.py", str(dist)]):
            subprocess.run([sys.executable, *args], cwd=source, env=env, check=True)
        preview = dist / "preview"
        verify_manifest(pin, json.loads((preview / "build.json").read_text(encoding="utf-8")))
        require(not any(p.is_symlink() for p in preview.rglob("*")), "symlink in GUI output")
        target = out / "preview"
        require(target.is_dir() and not target.is_symlink(), "missing main preview")
        shutil.rmtree(target)
        shutil.copytree(preview, target)
        verify_manifest(pin, json.loads((target / "build.json").read_text(encoding="utf-8")))
        print("APPROVED_GUI_PROMOTION_PASS", pin["source_sha"], pin["ui_run_id"], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--main-sha", required=True)
    parser.add_argument("--branch", required=True)
    args = parser.parse_args()
    promote(args.out.resolve(), args.main_sha, args.branch)
