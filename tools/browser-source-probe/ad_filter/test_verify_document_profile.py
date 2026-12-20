# SPDX-License-Identifier: AGPL-3.0-only
import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from verify_document_profile import MAX_LIST_BYTES, MIB, verify


def digest(raw):
    return hashlib.sha256(raw).hexdigest()


class VerifyProfileTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.manifest = self.root / "profile.json"
        self.resource = b'[{"name":"inert"}]\n'
        self.rules = b"fixture.example##.sponsor\n"
        (self.root / "resources.json").write_bytes(self.resource)
        (self.root / "list.txt").write_bytes(self.rules)
        self.profile = {"schema": 2, "resources": {"file": "resources.json", "sha256": digest(self.resource)},
                        "lists": [{"file": "list.txt", "sha256": digest(self.rules), "permission_mask": 1}]}

    def write(self):
        raw = json.dumps(self.profile).encode("utf-8")
        self.manifest.write_bytes(raw)
        return digest(raw)

    def test_exact_inputs_and_permissions(self):
        result = verify(self.manifest, self.write())
        self.assertEqual(result["resources"].encode(), self.resource)
        self.assertEqual(result["lists"], [{"text": self.rules.decode(), "permission_mask": 1}])

    def test_mask_cannot_change_under_an_existing_pin(self):
        pin = self.write()
        self.profile["lists"][0]["permission_mask"] = 255
        self.write()
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch: profile.json"):
            verify(self.manifest, pin)

    def test_asset_tamper_is_rejected(self):
        pin = self.write()
        (self.root / "resources.json").write_bytes(self.resource + b" ")
        with self.assertRaisesRegex(ValueError, "SHA-256 mismatch: resources.json"):
            verify(self.manifest, pin)

    def test_large_upstream_list_passes_but_cap_still_applies(self):
        raw = b"!" * (5 * MIB) + b"\n"
        (self.root / "list.txt").write_bytes(raw)
        self.profile["lists"][0]["sha256"] = digest(raw)
        self.assertEqual(len(verify(self.manifest, self.write())["lists"][0]["text"]), len(raw))

        with (self.root / "list.txt").open("wb") as oversized:
            oversized.truncate(MAX_LIST_BYTES + 1)
        with self.assertRaisesRegex(ValueError, "invalid input size: list.txt"):
            verify(self.manifest, self.write())

    def test_directory_escape_is_rejected(self):
        self.profile["lists"][0]["file"] = "../list.txt"
        with self.assertRaisesRegex(ValueError, "invalid or duplicate"):
            verify(self.manifest, self.write())

    def test_duplicate_case_alias_is_rejected(self):
        self.profile["lists"].append(dict(self.profile["lists"][0], file="List.txt"))
        with self.assertRaisesRegex(ValueError, "invalid or duplicate"):
            verify(self.manifest, self.write())


if __name__ == "__main__":
    unittest.main()
