# SPDX-License-Identifier: AGPL-3.0-only
"""Bounded verification of the preserved official input; never extract or execute it."""
import hashlib
import json
import re
import zipfile

HEX = re.compile(r"[a-f0-9]{64}")
COMPONENT = re.compile(r"[a-p]{32}-(?:list[.]txt|resources[.]json)")
LEGACY_SCOPE = "Brave classified Standard network script/image GET and static page CSS only"
NETWORK_SCOPE = "Brave classified Standard network script/image GET, third-party stylesheet/font/XHR/ping GET and static page CSS only"
SCOPE = "Brave classified Standard network, reviewed local script/CSS/image stubs, dynamic CSS and bounded reversible procedural hides, explicit typed-navigation removeparam"
ACCEPTED_SCOPES = (LEGACY_SCOPE, NETWORK_SCOPE, SCOPE)
METADATA = {"profile.json", "catalog.json", "SOURCE_RECEIPT.json"}
MAX_TOTAL = 40 * 1024 * 1024


def verify_archive(path, expected):
    if (not isinstance(expected, str) or not HEX.fullmatch(expected)
            or not path.is_file() or path.is_symlink()
            or not 0 < path.stat().st_size <= MAX_TOTAL):
        raise ValueError("Invalid Brave source archive identity")
    with zipfile.ZipFile(path) as z:
        index = {i.filename: i for i in z.infolist()}
        if (len(index) != len(z.infolist()) or len(index) != 11
                or not METADATA <= index.keys()
                or any(n not in METADATA and not COMPONENT.fullmatch(n) for n in index)
                or any(i.is_dir() for i in index.values())
                or sum(i.file_size for i in index.values()) > MAX_TOTAL):
            raise ValueError("Invalid Brave source archive membership")
        def part(name, limit):
            if not 0 < index[name].file_size <= limit:
                raise ValueError("Invalid Brave source entry size")
            with z.open(index[name]) as f:
                data = f.read(limit + 1)
            if len(data) != index[name].file_size:
                raise ValueError("Incomplete Brave source entry")
            return data
        def sha(data):
            return hashlib.sha256(data).hexdigest()
        profile_bytes = part("profile.json", 64 * 1024)
        if sha(profile_bytes) != expected:
            raise ValueError("Brave profile digest mismatch")
        profile = json.loads(profile_bytes)
        receipt = json.loads(part("SOURCE_RECEIPT.json", 64 * 1024))
        if (receipt.get("schema") != 1 or receipt.get("profileSha256") != expected
                or receipt.get("engine") != "adblock-rust-0.13.7"
                or receipt.get("scope") not in ACCEPTED_SCOPES or receipt.get("publicReleaseAuthorized") is not False
                or sha(part("catalog.json", 512 * 1024)) != receipt.get("catalogSha256")):
            raise ValueError("Brave source receipt mismatch")
        components = receipt.get("components")
        rows = profile.get("lists")
        resources = profile.get("resources")
        if (not isinstance(components, dict) or set(components) != index.keys() - METADATA
                or not isinstance(rows, list) or len(rows) != 7 or not isinstance(resources, dict)):
            raise ValueError("Brave component inventory incomplete")
        pins = {r["file"]: r["sha256"] for r in [*rows, resources]}
        if pins.keys() != components.keys():
            raise ValueError("Brave component manifest mismatch")
        for name, metadata in components.items():
            content = part(name, 8 * 1024 * 1024)
            if (metadata.get("bytes") != len(content) or metadata.get("sha256") != sha(content)
                    or pins[name] != metadata["sha256"]):
                raise ValueError("Brave source component mismatch: " + name)
        return {"profileSha256": expected, "sourceArchiveSha256": hashlib.sha256(path.read_bytes()).hexdigest(), "scope": receipt["scope"]}

