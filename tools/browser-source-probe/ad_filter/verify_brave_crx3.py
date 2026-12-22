# SPDX-License-Identifier: AGPL-3.0-only
"""Offline Brave component admission; no network, runtime activation, or Python app dependency.
Only pinned component developer keys and CRX3 full packages are admitted.
Authentication is over the signed archive, not an updater response checksum.
Install cryptography in the controlled engineering environment to run this tool.
"""
import base64
import hashlib
import io
import json
import re
import stat
import struct
import zipfile
from dataclasses import dataclass

from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, padding, rsa, utils

from verify_document_profile import MAX_LIST_BYTES, MAX_RESOURCE_BYTES, MAX_TOTAL_LIST_BYTES

CATALOG_REV = "70528df4d81c381d5b8073eabe52f3a9ef64489c"
CATALOG_SHA256 = "864219e416303d42f4573417bc7069b57adf4969a28f89c12e0d52af953120f0"
CATALOG_MAX_BYTES = 512 * 1024
MAX_CRX_BYTES = 16 * 1024 * 1024
MAX_HEADER_BYTES = 256 * 1024
MAX_PROOFS = 8
MAX_MANIFEST_BYTES = 64 * 1024
MAX_TOTAL_CRX_BYTES = 40 * 1024 * 1024
RESOURCE_ID = "mfddibmblmbccpadfndgakiopmmhebop"
# Brave's exact full SHA-256 developer-key pin:
# brave-core a112365133a389d3334ac7eeec1f5da9b9092240
# components/brave_shields/core/common/brave_shield_constants.h
RESOURCE_KEY_SHA256 = "c53381c1bc122f035d360a8efcc741efc6971a07291c972c182e1ad576a659fc"
# CRX3 encoding and PKCS#1 v1.5/ECDSA SHA-256 signature behavior:
# chromium/src components/crx_file/crx3.proto and crx_verifier.cc.
COMPONENT_IDS = frozenset((
    "iodkpdagapdfkphljnddpjlldadblomo", "kihnoaefogbkmblfimmibknnmkllbhlf",
    "adcocjohghhfpidemphmcmlmhnfgikei", "cdbbhgbmjhfnhnmgeddbliobbofkgdhe",
    "kngnhekncocklpapdojnmkldddmkfkcb", "bbdbpabdgchlfdnodilcdnfhlkmggbaj",
    "bfpgedeaaibpoidldhjcknekahbikncb", RESOURCE_ID,
))
ID_TRANSLATION = str.maketrans("0123456789abcdef", "abcdefghijklmnop")


@dataclass(frozen=True)
class ComponentSpec:
    component_id: str
    key_sha256: str
    filename: str
    max_payload_bytes: int
    permission_mask: int = 0
    first_party: bool | None = None

    @property
    def profile_filename(self):
        return self.component_id + "-" + self.filename


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def component_id(key_sha256):
    if not isinstance(key_sha256, str) or not re.fullmatch(r"[0-9a-f]{64}", key_sha256):
        raise ValueError("invalid full developer key SHA-256")
    return key_sha256[:32].translate(ID_TRANSLATION)


def strict_json(data):
    def pairs(items):
        result = {}
        for key, value in items:
            if key in result:
                raise ValueError("duplicate JSON key")
            result[key] = value
        return result
    def bad_constant(_):
        raise ValueError("non-JSON number")
    return json.loads(data.decode("utf-8"), object_pairs_hook=pairs,
                      parse_constant=bad_constant)


def key_hash(encoded):
    if not isinstance(encoded, str) or not 0 < len(encoded) <= 4096:
        raise ValueError("invalid manifest/catalog developer key")
    try:
        return sha256(base64.b64decode(encoded, validate=True))
    except (ValueError, TypeError) as error:
        raise ValueError("invalid base64 developer key") from error


def pinned_specs(catalog):
    """Catalog itself remains pinned to the reviewed revision. New catalog trust
    or component membership/permissions requires review, not automatic elevation."""
    if not 0 < len(catalog) <= CATALOG_MAX_BYTES or sha256(catalog) != CATALOG_SHA256:
        raise ValueError("catalog does not match reviewed SHA-256")
    rows = strict_json(catalog)
    specs = []
    if not isinstance(rows, list):
        raise ValueError("invalid catalog")
    for row in rows:
        if row.get("default_enabled") is not True or (
            row.get("platforms") and "WINDOWS" not in row["platforms"]
        ):
            continue
        key = key_hash(row["list_text_component"]["base64_public_key"])
        cid = row["list_text_component"]["component_id"]
        mask = row.get("permission_mask")
        first_party = row.get("first_party_protections")
        if (cid != component_id(key) or cid not in COMPONENT_IDS - {RESOURCE_ID} or
            type(mask) is not int or not 0 <= mask <= 255 or
            (first_party is not None and type(first_party) is not bool)):
            raise ValueError("invalid pinned list identity or classification")
        specs.append(ComponentSpec(cid, key, "list.txt", MAX_LIST_BYTES, mask, first_party))
    specs.append(ComponentSpec(RESOURCE_ID, RESOURCE_KEY_SHA256, "resources.json", MAX_RESOURCE_BYTES))
    if ({spec.component_id for spec in specs} != COMPONENT_IDS or len(specs) != len(COMPONENT_IDS)
        or RESOURCE_ID != component_id(RESOURCE_KEY_SHA256)):
        raise ValueError("pinned component membership changed")
    return specs


def version(value):
    # Chromium versions compare numeric components; trailing zeroes are equivalent.
    if not isinstance(value, str) or not re.fullmatch(r"(?:0|[1-9][0-9]{0,7})(?:\.(?:0|[1-9][0-9]{0,7})){1,3}", value):
        raise ValueError("invalid component version")
    parts = tuple(map(int, value.split(".")))
    return parts + (0,) * (4 - len(parts))


def fields(data, allowed, max_fields):
    """Strict, bounded reader for the length-delimited fields in Chromium CRX3
    proto2. Unknown fields, varint overflow and noncanonical encodings fail shut."""
    pos = 0
    result = {}
    def varint():
        nonlocal pos
        value = 0
        for shift in range(0, 35, 7):
            if pos >= len(data):
                raise ValueError("truncated protobuf varint")
            byte = data[pos]
            pos += 1
            value |= (byte & 127) << shift
            if byte < 128:
                if shift and byte == 0 or value > 0xffffffff:
                    raise ValueError("noncanonical protobuf varint")
                return value
        raise ValueError("protobuf varint overflow")
    count = 0
    while pos < len(data):
        tag = varint()
        number, wire = tag >> 3, tag & 7
        if wire != 2 or number not in allowed:
            raise ValueError("unsupported CRX3 protobuf field")
        size = varint()
        count += 1
        if count > max_fields or size > len(data) - pos:
            raise ValueError("invalid CRX3 protobuf field length/count")
        result.setdefault(number, []).append(data[pos:pos + size])
        pos += size
    return result


def exactly_one(mapping, number):
    values = mapping.get(number, [])
    if len(values) != 1 or not values[0]:
        raise ValueError("missing or duplicate CRX3 field")
    return values[0]


def verify_signature(key, sig, kind, digest):
    try:
        public = serialization.load_der_public_key(key)
        if (kind == 2 and isinstance(public, rsa.RSAPublicKey) and
            2048 <= public.key_size <= 8192 and len(sig) == (public.key_size + 7) // 8):
            # Chromium verifier explicitly uses RSA_PKCS1_SHA256 (not the
            # older ambiguous PSS comment in the .proto declaration).
            public.verify(sig, digest, padding.PKCS1v15(), utils.Prehashed(hashes.SHA256()))
        elif (kind == 3 and isinstance(public, ec.EllipticCurvePublicKey)
              and isinstance(public.curve, ec.SECP256R1) and 0 < len(sig) <= 80):
            public.verify(sig, digest, ec.ECDSA(utils.Prehashed(hashes.SHA256())))
        else:
            raise ValueError("unsupported CRX3 proof key type/size")
    except (InvalidSignature, TypeError) as error:
        raise ValueError("invalid CRX3 signature") from error


def verified_zip(crx, spec):
    if not isinstance(crx, bytes) or not 12 < len(crx) <= MAX_CRX_BYTES:
        raise ValueError("CRX package outside size limit")
    if spec.component_id != component_id(spec.key_sha256):
        raise ValueError("component ID does not match trusted developer key")
    magic, revision, size = struct.unpack_from("<4sII", crx)
    if magic != b"Cr24" or revision != 3 or not 0 < size <= MAX_HEADER_BYTES or 12 + size >= len(crx):
        raise ValueError("invalid full CRX3 header")
    header = crx[12:12 + size]
    if any(sig in header for sig in (b"PK\x05\x06", b"PK\x06\x07", b"PK\x06\x06")):
        raise ValueError("ZIP end marker inside CRX header")
    outer = fields(header, {2, 3, 4, 10000}, MAX_PROOFS + 2)
    if len(outer.get(4, [])) > 1:
        raise ValueError("duplicate verified_contents")
    signed = exactly_one(outer, 10000)
    encoded_id = exactly_one(fields(signed, {1}, 1), 1)
    if encoded_id != bytes.fromhex(spec.key_sha256[:32]):
        raise ValueError("signed component ID differs from pinned developer key")
    proofs = [(kind, raw) for kind in (2, 3) for raw in outer.get(kind, [])]
    if not 1 <= len(proofs) <= MAX_PROOFS:
        raise ValueError("invalid CRX proof count")
    # Signature covers this exact signed header and the exact remaining ZIP
    # bytes. No network-provided digest or unsigned manifest is trusted.
    archive = crx[12 + size:]
    h = hashlib.sha256()
    h.update(b"CRX3 SignedData\x00")
    h.update(struct.pack("<I", len(signed)))
    h.update(signed)
    h.update(archive)
    digest = h.digest()
    seen = set()
    for kind, raw in proofs:
        proof = fields(raw, {1, 2}, 2)
        key, sig = exactly_one(proof, 1), exactly_one(proof, 2)
        pin = sha256(key)
        if pin in seen or not 0 < len(key) <= 2048 or not 0 < len(sig) <= 1024:
            raise ValueError("invalid or duplicate CRX proof")
        verify_signature(key, sig, kind, digest)
        seen.add(pin)
    if spec.key_sha256 not in seen:
        raise ValueError("missing full pinned developer key proof")
    return archive


def read_verified_package(crx, spec):
    """Pure admission: never extract archives to the filesystem or execute payloads."""
    archive = verified_zip(crx, spec)
    permitted = {"manifest.json": MAX_MANIFEST_BYTES, spec.filename: spec.max_payload_bytes}
    # Chrome's extension packager may attach signed verification metadata.
    # Such entries are never read or consumed; allow only the explicit names.
    optional = {"_metadata/verified_contents.json": MAX_MANIFEST_BYTES,
                "_metadata/computed_hashes.json": MAX_MANIFEST_BYTES,
                "_metadata/": 0}
    try:
        with zipfile.ZipFile(io.BytesIO(archive)) as zf:
            entries = {}
            for info in zf.infolist():
                name = info.filename
                mode = info.external_attr >> 16
                if (info.orig_filename != name or name.casefold() in entries
                    or name not in permitted.keys() | optional.keys()
                    or (stat.S_IFMT(mode) not in (0, stat.S_IFREG, stat.S_IFDIR))
                    or info.is_dir() != (name == "_metadata/")
                    or info.flag_bits & 1
                    or info.compress_type not in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED)
                    or info.file_size > (permitted[name] if name in permitted else optional[name])):
                    raise ValueError("unsupported ZIP entry or size")
                entries[name.casefold()] = info
            if not permitted.keys() <= entries.keys():
                raise ValueError("missing manifest or component payload")
            def read(name):
                with zf.open(entries[name]) as stream:
                    raw = stream.read(permitted[name] + 1)
                    if not 0 < len(raw) <= permitted[name] or len(raw) != entries[name].file_size:
                        raise ValueError("invalid ZIP payload length")
                    return raw
            manifest = strict_json(read("manifest.json"))
            if (not isinstance(manifest, dict) or type(manifest.get("manifest_version")) is not int or manifest.get("manifest_version") != 2
                or key_hash(manifest.get("key")) != spec.key_sha256):
                raise ValueError("signed manifest key/version schema mismatch")
            ver = manifest.get("version")
            version(ver)
            payload = read(spec.filename)
    except (zipfile.BadZipFile, NotImplementedError, RuntimeError, EOFError) as error:
        raise ValueError("invalid signed ZIP archive") from error
    if spec.filename == "resources.json":
        resources = strict_json(payload)
        if not isinstance(resources, list) or len(resources) > 8192 or not all(isinstance(x, dict) for x in resources):
            raise ValueError("invalid resources registry schema")
    else:
        payload.decode("utf-8")
    return {"version": ver, "sha256": sha256(payload), "bytes": len(payload)}, payload


def check_floor(new, floor):
    if (not isinstance(floor, dict) or
        not isinstance(floor.get("sha256"), str) or not re.fullmatch("[0-9a-f]{64}", floor["sha256"])
        or type(floor.get("bytes")) is not int or floor["bytes"] <= 0):
        raise ValueError("missing trusted installed receipt")
    a, b = version(new["version"]), version(floor.get("version"))
    if a < b or (a == b and (new["sha256"] != floor["sha256"] or new["bytes"] != floor["bytes"])):
        raise ValueError("component rollback or same-version mutation")


def assemble_verified_snapshot(specs, crxs, bundled_floor, accepted_floor):
    """All-or-nothing candidate. The caller supplies independently trusted floors
    from the shipped and last accepted profiles, never a response/download.
    No persistent state, signature claim, or runtime activation is written here."""
    expected = {spec.component_id for spec in specs}
    files = {spec.profile_filename for spec in specs}
    if len(expected) != len(specs) or set(crxs) != expected or set(bundled_floor) != files or set(accepted_floor) != files:
        raise ValueError("incomplete component or trusted receipt set")
    if any(not isinstance(b, bytes) or not 12 < len(b) <= MAX_CRX_BYTES for b in crxs.values()) or sum(map(len, crxs.values())) > MAX_TOTAL_CRX_BYTES:
        raise ValueError("invalid combined CRX size")
    payloads, receipt, lists = {}, {}, []
    total = 0
    resources = None
    for spec in specs:
        name = spec.profile_filename
        info, raw = read_verified_package(crxs[spec.component_id], spec)
        check_floor(info, bundled_floor[name])
        check_floor(info, accepted_floor[name])
        receipt[name], payloads[name] = info, raw
        part = {"file": name, "sha256": info["sha256"]}
        if spec.filename == "resources.json":
            if resources is not None:
                raise ValueError("duplicate resources registry")
            resources = part
        else:
            total += len(raw)
            if total > MAX_TOTAL_LIST_BYTES:
                raise ValueError("combined list size exceeded")
            lists.append({**part, "permission_mask": spec.permission_mask,
                          "upstream_component": spec.component_id,
                          "upstream_first_party": spec.first_party})
    if resources is None or not lists:
        raise ValueError("incomplete profile")
    profile = {"schema": 2, "lists": lists, "resources": resources,
        "provenance": {"catalog_revision": CATALOG_REV,
                       "catalog_sha256": CATALOG_SHA256,
                       "acquisition": "offline-verified-pinned-developer-crx3",
                       "component_versions": {name: value["version"] for name, value in receipt.items()},
                       "production_authorized": False}}
    return profile, payloads, receipt


def admit_brave_snapshot(catalog, crxs, bundled_floor, accepted_floor):
    return assemble_verified_snapshot(pinned_specs(catalog), crxs, bundled_floor, accepted_floor)
