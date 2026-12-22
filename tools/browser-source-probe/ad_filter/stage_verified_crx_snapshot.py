#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
"""Development-only CRX3 qualification. No scheduler or runtime activation.
Read complete local packages, or explicitly supplied official CRX URLs.
The two receipt pins must come from independently trusted installed snapshots.
Produce one new, non-overwriting candidate archive; never replace an active cache.
"""
import argparse
import io
import json
import os
from pathlib import Path
import re
import ssl
import tempfile
import time
from urllib.parse import urlsplit
from urllib.request import HTTPSHandler, HTTPRedirectHandler, ProxyHandler, Request, build_opener
import zipfile

from verify_brave_crx3 import (
    CATALOG_MAX_BYTES, CATALOG_REV, CATALOG_SHA256, MAX_CRX_BYTES, MAX_TOTAL_CRX_BYTES,
    admit_brave_snapshot, pinned_specs, sha256, strict_json,
)

RECEIPT_MAX_BYTES = 64 * 1024
PLAN_MAX_BYTES = 64 * 1024
TRANSFER_TIMEOUT_SECONDS = 45
CHUNK_BYTES = 64 * 1024


def read_bounded(path, limit):
    if not path.is_file() or path.is_symlink():
        raise ValueError("expected regular input file")
    with path.open("rb") as stream:
        data = stream.read(limit + 1)
    if not 0 < len(data) <= limit:
        raise ValueError("input outside size limit")
    return data


def read_floor(path, expected):
    data = read_bounded(path, RECEIPT_MAX_BYTES)
    if not re.fullmatch("[0-9a-f]{64}", expected) or sha256(data) != expected:
        raise ValueError("trusted receipt pin mismatch")
    doc = strict_json(data)
    if not isinstance(doc, dict) or type(doc.get("schema")) is not int or doc["schema"] != 1 or not isinstance(doc.get("components"), dict):
        raise ValueError("invalid trusted receipt")
    return doc["components"]


def official_crx_url(value):
    # Deliberately conservative: only the reviewed Brave production CRX blob
    # host/prefix, no credentials, query, fragments, encoded path or redirect.
    if not isinstance(value, str) or not 0 < len(value) <= 2048 or not value.isascii():
        raise ValueError("invalid CRX URL")
    p = urlsplit(value)
    if (p.scheme != "https" or p.netloc != "crxdownload.brave.com" or
        not re.fullmatch(r"/crx/blobs/[A-Za-z0-9_-][A-Za-z0-9._/-]*", p.path)
        or any(part in ("", ".", "..") for part in p.path.split("/")[3:])
        or p.query or p.fragment):
        raise ValueError("unreviewed CRX URL")
    # Reject URL parser normalizing whitespace/control characters.
    if value != p.geturl():
        raise ValueError("noncanonical CRX URL")
    return value


class NoRedirect(HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        raise ValueError("CRX redirect not admitted")


def fetch_explicit_crx(url, limit=MAX_CRX_BYTES, opener=None):
    """Qualification download, not an updater client or trust in HTTP metadata.
    TLS checked; no cookies, credentials, page data or third-party redirects.
    caller still MUST verify the pinned component CRX3 signature."""
    url = official_crx_url(url)
    if not 0 < limit <= MAX_CRX_BYTES:
        raise ValueError("invalid download size budget")
    if opener is None:
        opener = build_opener(ProxyHandler({}), HTTPSHandler(context=ssl.create_default_context()), NoRedirect())
    request = Request(url, headers={"User-Agent": "ArSonMix-CRX-Qualification/1",
                                    "Accept-Encoding": "identity"})
    deadline = time.monotonic() + TRANSFER_TIMEOUT_SECONDS
    with opener.open(request, timeout=5) as response:
        if response.status != 200 or response.geturl() != url or response.headers.get("Content-Encoding", "identity").lower() != "identity":
            raise ValueError("unexpected CRX download response")
        sizes = response.headers.get_all("Content-Length", [])
        if len(sizes) > 1 or (sizes and not re.fullmatch(r"[0-9]{1,9}", sizes[0])):
            raise ValueError("invalid download Content-Length")
        expected = int(sizes[0]) if sizes else None
        if expected is not None and not 0 < expected <= limit:
            raise ValueError("declared CRX size outside budget")
        data = bytearray()
        while True:
            if time.monotonic() >= deadline:
                raise ValueError("CRX transfer deadline exceeded")
            block = response.read1(min(CHUNK_BYTES, limit + 1 - len(data)))
            if time.monotonic() >= deadline:
                raise ValueError("CRX transfer deadline exceeded")
            if not block:
                break
            data.extend(block)
            if len(data) > limit:
                raise ValueError("CRX download exceeds size budget")
        if not data or (expected is not None and len(data) != expected):
            raise ValueError("missing or truncated CRX download")
    return bytes(data)


def collect_crxs(catalog, package_directory=None, plan=None, opener=None):
    specs = pinned_specs(catalog)
    if (package_directory is None) == (plan is None):
        raise ValueError("supply exactly one local package directory or explicit URL plan")
    if plan is not None:
        if not isinstance(plan, dict) or set(plan) != {spec.component_id for spec in specs}:
            raise ValueError("invalid or incomplete explicit URL plan")
        # Validate every destination before any request.
        for url in plan.values():
            official_crx_url(url)
    crxs = {}
    total = 0
    for spec in specs:
        limit = min(MAX_CRX_BYTES, MAX_TOTAL_CRX_BYTES - total)
        if limit <= 0:
            raise ValueError("combined CRX package size budget exceeded")
        if package_directory is not None:
            value = read_bounded(package_directory / (spec.component_id + ".crx"), limit)
        else:
            value = fetch_explicit_crx(plan[spec.component_id], limit, opener)
        crxs[spec.component_id] = value
        total += len(value)
    return crxs


def encode_candidate(catalog, profile, payloads, receipt, crxs):
    # This is only called on admitted in-memory payloads. Retain the signed
    # inputs' digests and exact bytes; the archive deliberately cannot report
    # production authorization or activate any engine.
    manifest = (json.dumps(profile, indent=2, sort_keys=True) + "\n").encode("utf-8")
    source_receipt = {"schema": 1, "catalogRevision": CATALOG_REV, "catalogSha256": sha256(catalog),
                      "profileSha256": sha256(manifest), "components": receipt,
                      "acquisition": "offline-verified-pinned-developer-crx3",
                      "crx3Sha256": {cid: sha256(raw) for cid, raw in crxs.items()},
                      "publicReleaseAuthorized": False, "productionAuthorized": False}
    files = {"catalog.json": catalog, "profile.json": manifest,
             "SOURCE_RECEIPT.json": (json.dumps(source_receipt, indent=2, sort_keys=True) + "\n").encode("utf-8"),
             **payloads, **{f"crx3/{cid}.crx": raw for cid, raw in crxs.items()}}
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
        for name, content in sorted(files.items()):
            entry = zipfile.ZipInfo(name, (1980, 1, 1, 0, 0, 0))
            entry.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(entry, content)
    return out.getvalue()


def stage_candidate(catalog, crxs, bundled_floor, accepted_floor):
    profile, payloads, receipt = admit_brave_snapshot(catalog, crxs, bundled_floor, accepted_floor)
    return encode_candidate(catalog, profile, payloads, receipt, crxs)


def publish_candidate(destination, data):
    """Atomic, complete candidate publication with no replacement: create the
    temp file beside the target, fsync bytes, hardlink new name exclusively.
    A filesystem without hardlinks fails closed. No active pointer changed."""
    if destination.exists() or destination.is_symlink():
        raise ValueError("refuse to replace candidate archive")
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(dir=destination.parent, prefix=".armix-brave-", suffix=".tmp", delete=False) as stream:
            temporary = Path(stream.name)
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        os.link(temporary, destination)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("catalog", type=Path)
    cli.add_argument("bundled_receipt", type=Path)
    cli.add_argument("bundled_receipt_sha256")
    cli.add_argument("accepted_receipt", type=Path)
    cli.add_argument("accepted_receipt_sha256")
    cli.add_argument("output", type=Path, help="new candidate archive, never an active runtime path")
    source = cli.add_mutually_exclusive_group(required=True)
    source.add_argument("--packages", type=Path, help="directory containing full signed <component-id>.crx files")
    source.add_argument("--explicit-url-plan", type=Path, help="exact mapping of pinned component IDs to explicit official HTTPS blob URLs")
    args = cli.parse_args()
    catalog = read_bounded(args.catalog, CATALOG_MAX_BYTES)
    bundled_floor = read_floor(args.bundled_receipt, args.bundled_receipt_sha256)
    accepted_floor = read_floor(args.accepted_receipt, args.accepted_receipt_sha256)
    expected = {spec.profile_filename for spec in pinned_specs(catalog)}
    if set(bundled_floor) != expected or set(accepted_floor) != expected:
        raise ValueError("incomplete trusted receipt")
    if args.output.exists() or args.output.is_symlink():
        raise ValueError("refuse to replace candidate archive")
    plan = strict_json(read_bounded(args.explicit_url_plan, PLAN_MAX_BYTES)) if args.explicit_url_plan else None
    crxs = collect_crxs(catalog, args.packages, plan)
    candidate = stage_candidate(catalog, crxs, bundled_floor, accepted_floor)
    publish_candidate(args.output, candidate)
    print("OFFLINE_CRX3_CANDIDATE_ONLY", sha256(candidate))


if __name__ == "__main__":
    main()
