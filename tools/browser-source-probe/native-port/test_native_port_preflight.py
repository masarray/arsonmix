from pathlib import Path
import tempfile
import unittest

import native_port_preflight as p


class TestPreflight(unittest.TestCase):
    def test_source_tampering(self):
        data = b"original\n"
        row = dict(repo="brave", path="a.cc", bytes=len(data),
                   sha256=p.sha256(data), git_blob_sha1=p.git_blob(data))
        self.assertEqual(p.verify_bytes(row, data), data)
        with self.assertRaises(ValueError):
            p.verify_bytes(row, b"originaL\n")

    def test_paths_and_both_patch_header_styles(self):
        for value in ("../outside", "/tmp/foo", "v8/../x", "C:/secret", "a//b", "."):
            with self.assertRaises(ValueError):
                p.safe_path(value)
        self.assertEqual(p.patch_targets(b"diff --git a/foo.cc b/foo.cc\n"), {"foo.cc"})
        self.assertEqual(p.patch_targets(b"diff --git foo.cc foo.cc\n", "v8"), {"v8/foo.cc"})
        with self.assertRaises(ValueError):
            p.patch_targets(b"diff --git ../a ../a\n")

    def test_complete_cef_inventory_and_overlap(self):
        patches = {("cef", "patch/patch.cfg"): b"patches = [{'name':'sample','path':'v8'}]\n",
                   ("cef", "patch/patches/sample.patch"): b"diff --git foo.cc foo.cc\n"}
        result = p.cef_patch_overlap(patches, {"v8/foo.cc"})
        self.assertEqual(result["configured_patches"], 1)
        self.assertEqual(result["direct_target_overlaps"][0]["targets"], ["v8/foo.cc"])
        del patches[("cef", "patch/patches/sample.patch")]
        with self.assertRaises((KeyError, ValueError)):
            p.cef_patch_overlap(patches, {"v8/foo.cc"})

    def test_patch_application_and_postimage(self):
        before, after = b"old\n", b"new\n"
        old, new = p.git_blob(before), p.git_blob(after)
        patch = (f"diff --git a/foo.cc b/foo.cc\nindex {old}..{new} 100644\n"
                 "--- a/foo.cc\n+++ b/foo.cc\n@@ -1 +1 @@\n-old\n+new\n").encode()
        probe = dict(target="foo.cc", patch="foo.patch", old=old, new=new)
        sources = {("brave", "foo.patch"): patch,
                   ("chromium_brave", "foo.cc"): before,
                   ("chromium_cef", "foo.cc"): before}
        for details in p.patch_probe(probe, sources)["revisions"].values():
            self.assertTrue(all(details.values()))
        sources[("brave", "foo.patch")] = patch.replace(b"+new", b"+changed")
        for details in p.patch_probe(probe, sources)["revisions"].values():
            self.assertTrue(details["applied"])
            self.assertFalse(details["postimage_matches"])

    def test_lock_is_immutable_source_inventory(self):
        lock = p.read_lock()
        self.assertEqual(len(lock["sources"]), 176)
        self.assertEqual(len(lock["patch_probes"]), 11)
        self.assertNotEqual(lock["repositories"]["chromium_brave"]["version"],
                            lock["repositories"]["chromium_cef"]["version"])

if __name__ == "__main__":
    unittest.main()
