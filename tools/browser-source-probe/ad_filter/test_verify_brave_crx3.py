# SPDX-License-Identifier: AGPL-3.0-only
import base64
import io
import json
import struct
import unittest
import zipfile

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, padding, rsa
from verify_brave_crx3 import (
    MAX_CRX_BYTES, MAX_HEADER_BYTES, ComponentSpec, assemble_verified_snapshot,
    component_id, pinned_specs, read_verified_package, sha256, verified_zip, version,
)


def varint(n):
    out = []
    while n >= 128:
        out.append((n & 127) | 128)
        n >>= 7
    return bytes(out + [n])


def field(n, data):
    return varint((n << 3) | 2) + varint(len(data)) + data


def der(private):
    return private.public_key().public_bytes(serialization.Encoding.DER,
                                             serialization.PublicFormat.SubjectPublicKeyInfo)


def make_spec(private, name, max_bytes=256):
    pin = sha256(der(private))
    return ComponentSpec(component_id(pin), pin, name, max_bytes, 1, True)


def archive(private, spec, payload, ver="1.0.2", *, manifest_key=None,
            manifest_extra=None, extra_members=()):
    stream = io.BytesIO()
    with zipfile.ZipFile(stream, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        manifest = {"manifest_version": 2, "name": "fixture",
                    "key": base64.b64encode(der(manifest_key or private)).decode(), "version": ver}
        if manifest_extra:
            manifest.update(manifest_extra)
        zf.writestr("manifest.json", json.dumps(manifest))
        zf.writestr(spec.filename, payload)
        for name, raw in extra_members:
            zf.writestr(name, raw)
    return stream.getvalue()


def sign_crx(private, spec, zipped, *, extra=(), declared_id=None, duplicate_signed=False):
    signed = field(1, declared_id if declared_id is not None else bytes.fromhex(spec.key_sha256[:32]))
    message = b"CRX3 SignedData\x00" + struct.pack("<I", len(signed)) + signed + zipped
    header = field(10000, signed)
    if duplicate_signed:
        header += field(10000, signed)
    for key in (private, *extra):
        if isinstance(key, rsa.RSAPrivateKey):
            kind, sig = 2, key.sign(message, padding.PKCS1v15(), hashes.SHA256())
        else:
            kind, sig = 3, key.sign(message, ec.ECDSA(hashes.SHA256()))
        header += field(kind, field(1, der(key)) + field(2, sig))
    return b"Cr24" + struct.pack("<II", 3, len(header)) + header + zipped


def receipt(ver, data):
    return {"version": ver, "sha256": sha256(data), "bytes": len(data)}


class CrxAdmissionTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.key = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        cls.foreign = rsa.generate_private_key(public_exponent=65537, key_size=2048)
        cls.publisher = ec.generate_private_key(ec.SECP256R1())
        cls.list_spec = make_spec(cls.key, "list.txt")
        cls.resource_spec = make_spec(cls.foreign, "resources.json")
        cls.rules = b"||ads.fixture.example^"

    def package(self, key=None, spec=None, payload=None, ver="1.0.2", **kwargs):
        key, spec = key or self.key, spec or self.list_spec
        blob = archive(key, spec, self.rules if payload is None else payload, ver, **kwargs)
        return sign_crx(key, spec, blob)

    def test_real_signature_and_exact_payload(self):
        zipped = archive(self.key, self.list_spec, self.rules)
        crx = sign_crx(self.key, self.list_spec, zipped, extra=(self.publisher,))
        info, payload = read_verified_package(crx, self.list_spec)
        self.assertEqual((info, payload), (receipt("1.0.2", self.rules), self.rules))

    def test_ec_developer_proof(self):
        spec = make_spec(self.publisher, "list.txt")
        self.assertEqual(read_verified_package(self.package(self.publisher, spec), spec)[1], self.rules)

    def test_wrong_signer_even_with_correct_declared_id(self):
        # Attackers cannot impersonate the pinned ID by editing SignedData.
        with self.assertRaises(ValueError):
            read_verified_package(self.package(self.foreign), self.list_spec)

    def test_wrong_manifest_key(self):
        with self.assertRaises(ValueError):
            read_verified_package(self.package(manifest_key=self.foreign), self.list_spec)

    def test_tampered_zip_fails_before_parse(self):
        crx = bytearray(self.package())
        crx[-20] ^= 1
        with self.assertRaisesRegex(ValueError, "signature"):
            verified_zip(bytes(crx), self.list_spec)

    def test_tampered_signature(self):
        crx = bytearray(self.package())
        end = 12 + struct.unpack_from("<I", crx, 8)[0]
        crx[end - 1] ^= 1
        with self.assertRaisesRegex(ValueError, "signature"):
            verified_zip(bytes(crx), self.list_spec)

    def test_declared_id_mismatch_and_duplicate_signed_header(self):
        zipped = archive(self.key, self.list_spec, self.rules)
        for kwargs in ({"declared_id": b"x" * 16}, {"duplicate_signed": True}):
            with self.subTest(kwargs=kwargs), self.assertRaises(ValueError):
                verified_zip(sign_crx(self.key, self.list_spec, zipped, **kwargs), self.list_spec)

    def test_oversize_header_package_and_payload(self):
        for crx in (b"Cr24" + struct.pack("<II", 3, MAX_HEADER_BYTES + 1) + b"x",
                    b"x" * (MAX_CRX_BYTES + 1), self.package(payload=b"x" * 257)):
            with self.subTest(size=len(crx)), self.assertRaises(ValueError):
                read_verified_package(crx, self.list_spec)

    def test_unknown_and_path_traversal_entries_never_extracted(self):
        for member in ("evil.exe", "../list.txt", "LIST.TXT", "nested/list.txt"):
            with self.subTest(member=member), self.assertRaises(ValueError):
                read_verified_package(self.package(extra_members=((member, b"x"),)), self.list_spec)

    def test_invalid_manifest_and_resource_schema(self):
        for extra in ({"version": "1.00.2"}, {"version": "1.0.2.3.4"}, {"manifest_version": 2.0}):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                read_verified_package(self.package(manifest_extra=extra), self.list_spec)
        with self.assertRaises(ValueError):
            read_verified_package(self.package(self.foreign, self.resource_spec, b"{}"), self.resource_spec)

    def candidate(self, ver="1.0.2", rules=None):
        return {
            self.list_spec.component_id: self.package(payload=self.rules if rules is None else rules, ver=ver),
            self.resource_spec.component_id: self.package(self.foreign, self.resource_spec, b"[]", ver="1.0.2"),
        }

    def floors(self, ver="1.0.1"):
        return {self.list_spec.profile_filename: receipt(ver, self.rules),
                self.resource_spec.profile_filename: receipt("1.0.1", b"[]")}

    def test_complete_atomic_candidate_and_replay_floor(self):
        specs = [self.list_spec, self.resource_spec]
        bundled = self.floors()
        profile, payloads, accepted = assemble_verified_snapshot(specs, self.candidate(), bundled, bundled)
        self.assertFalse(profile["provenance"]["production_authorized"])
        self.assertEqual(payloads[self.list_spec.profile_filename], self.rules)
        self.assertEqual(profile["lists"][0]["permission_mask"], 1)
        self.assertTrue(profile["lists"][0]["upstream_first_party"])
        self.assertEqual(accepted[self.list_spec.profile_filename]["version"], "1.0.2")
        # Replays of byte-identical content are harmless/idempotent.
        self.assertEqual(assemble_verified_snapshot(specs, self.candidate(), bundled, accepted)[2], accepted)
        for bad in (self.candidate("1.0.1"), self.candidate("1.0.2", b"new"),
                    self.candidate("1.0.2.0", b"new")):
            with self.assertRaises(ValueError):
                assemble_verified_snapshot(specs, bad, bundled, accepted)
        self.assertEqual(accepted[self.list_spec.profile_filename]["version"], "1.0.2")
        self.assertEqual(version("1.0.2"), version("1.0.2.0"))

    def test_incomplete_snapshot_and_missing_floor(self):
        specs = [self.list_spec, self.resource_spec]
        candidate, floors = self.candidate(), self.floors()
        del candidate[self.resource_spec.component_id]
        with self.assertRaises(ValueError):
            assemble_verified_snapshot(specs, candidate, floors, floors)
        with self.assertRaises(ValueError):
            assemble_verified_snapshot(specs, self.candidate(), floors, {})

    def test_unreviewed_catalog_never_admitted(self):
        with self.assertRaisesRegex(ValueError, "reviewed SHA-256"):
            pinned_specs(b'[]')


if __name__ == "__main__":
    unittest.main()
