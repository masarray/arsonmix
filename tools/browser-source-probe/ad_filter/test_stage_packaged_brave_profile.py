# SPDX-License-Identifier: AGPL-3.0-only
import json
import tempfile
import unittest
from pathlib import Path

from prepare_brave_catalog import CATALOG_REV
from stage_packaged_brave_profile import RESOURCE_ID, digest, render
from verify_document_profile import verify


class StageTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.device = "a" * 32
        self.catalog = self.root / "catalog.json"
        self.lock = self.root / "lock.json"
        self.catalog.write_text(json.dumps([{
            "uuid": "default", "default_enabled": True, "platforms": ["WINDOWS"],
            "list_text_component": {"component_id": self.device}, "first_party_protections": True,
            "permission_mask": 1, "sources": [{"format": "Standard", "url": "https://example.org/list"}],
        }]), encoding="utf-8")
        self.approved = {"schema": 1, "catalog_revision": CATALOG_REV,
                         "catalog_sha256": digest(self.catalog.read_bytes()), "packager_revision": "1" * 40,
                         "mirror_revision": "2" * 40, "components": {}}
        for identifier, name, data in [(self.device, "list.txt", b"example.org##.ad\n"),
                                       (RESOURCE_ID, "resources.json", b"[{}]")]:
            (self.root / identifier).mkdir()
            (self.root / identifier / name).write_bytes(data)
            self.approved["components"][identifier] = {"version": "1.2.3", "sha256": digest(data)}

    def plan(self):
        self.lock.write_text(json.dumps(self.approved), encoding="utf-8")
        return render(self.catalog, self.lock, digest(self.lock.read_bytes()), self.root)

    def test_compiler_receives_exact_verified_components(self):
        profile, files = self.plan()
        self.assertEqual(profile["lists"][0]["permission_mask"], 1)
        self.assertIs(profile["lists"][0]["upstream_first_party"], True)
        self.assertIs(profile["provenance"]["production_authorized"], False)
        for name, data in files.items():
            (self.root / name).write_bytes(data)
        manifest = self.root / "profile.json"
        manifest.write_text(json.dumps(profile), encoding="utf-8")
        result = verify(manifest, digest(manifest.read_bytes()))
        self.assertEqual(result["lists"][0]["text"], "example.org##.ad\n")
        self.assertIs(result["lists"][0]["upstream_first_party"], True)

    def test_refuses_incomplete_lock(self):
        del self.approved["components"][RESOURCE_ID]
        with self.assertRaisesRegex(ValueError, "exactly"):
            self.plan()

    def test_refuses_component_changed_after_review(self):
        (self.root / self.device / "list.txt").write_bytes(b"another.example")
        with self.assertRaisesRegex(ValueError, "mismatch"):
            self.plan()


if __name__ == "__main__":
    unittest.main()
