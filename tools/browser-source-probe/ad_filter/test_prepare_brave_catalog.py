# SPDX-License-Identifier: AGPL-3.0-only
import hashlib
import json
import unittest

from prepare_brave_catalog import prepare

def row(identifier, **options):
    return {
        "uuid": identifier, "default_enabled": True,
        "list_text_component": {"component_id": "example"},
        "sources": [{"url": "https://example.org/list.txt", "format": "Standard"}],
        **options,
    }

def profile(rows, digest=None):
    data = json.dumps(rows).encode()
    return prepare(data, digest or hashlib.sha256(data).hexdigest())

class CatalogTest(unittest.TestCase):
    def test_desktop_defaults_keep_order_policy_and_language(self):
        result = profile([
            row("default", permission_mask=1, first_party_protections=True),
            row("optional", default_enabled=False),
            row("regional", langs=["id"], default_enabled=None),
            row("mobile", platforms=["ANDROID", "IOS"]),
            row("desktop", platforms=["WINDOWS", "LINUX"]),
        ])
        self.assertEqual([x["id"] for x in result["components"]], ["default", "desktop"])
        self.assertEqual(result["components"][0]["upstream_permission_mask"], 1)
        self.assertIs(result["components"][0]["upstream_first_party"], True)
        self.assertIsNone(result["components"][1]["upstream_permission_mask"])
        self.assertIsNone(result["components"][1]["upstream_first_party"])
        self.assertFalse(result["bundling_allowed"])

    def test_fails_on_mismatch_or_missing_default(self):
        with self.assertRaisesRegex(ValueError, "checksum"):
            profile([row("default")], "0" * 64)
        with self.assertRaisesRegex(ValueError, "missing Windows default"):
            profile([row("other")])

    def test_rejects_duplicates_and_unexpected_sources(self):
        for rows in [
            [row("default"), row("default")],
            [row("default", permission_mask=True)],
            [row("default", sources=[{"url": "file:///list.txt", "format": "Standard"}])],
            [row("default", sources=[{"url": "https://example.org/x", "format": "Unknown"}])],
        ]:
            with self.assertRaises(ValueError):
                profile(rows)
