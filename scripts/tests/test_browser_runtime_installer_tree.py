# SPDX-License-Identifier: AGPL-3.0-only
import json
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from verify_browser_runtime_tree import SDK, REQUIRED, RECEIPT, RUNTIME_MANIFEST, digest, verify

SOURCE = "a" * 40


class BrowserRuntimeInstallerTree(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name) / "portable"
        self.root.mkdir()
        self.build = self.root / "BUILD_PROVENANCE.json"
        self.runtime = self.root / "BrowserRuntime"
        self.write_build()

    def write_build(self, **kwargs):
        self.build.write_text(json.dumps({"sourceCommit": SOURCE, **kwargs}), encoding="utf-8")

    def stage(self):
        self.runtime.mkdir()
        files = {}
        for name in sorted(REQUIRED | {"locales/en-US.pak"}):
            path = self.runtime / name
            path.parent.mkdir(exist_ok=True)
            path.write_bytes(name.encode())
            files[name] = digest(path)
        return self.write_runtime(files)

    def write_runtime(self, files):
        manifest = self.runtime / RUNTIME_MANIFEST
        manifest.write_text(json.dumps({"sourceCommit": SOURCE, "sdkSha256": SDK, "files": files,
            "workspaceReceipt": dict.fromkeys(RECEIPT, True)}), encoding="utf-8")
        self.write_build(browserRuntimeDelivery="VERIFIED",
                         browserRuntime={"sourceCommit": SOURCE, "sdkSha256": SDK, "manifestSha256": digest(manifest)})
        return files

    def test_legacy_missing_runtime_remains_valid(self):
        self.assertEqual(verify(self.root, SOURCE), 0)
        self.runtime.mkdir()
        with self.assertRaisesRegex(ValueError, "Undeclared"):
            verify(self.root, SOURCE)

    def test_missing_runtime_cannot_build_core_only_setup(self):
        self.write_build(browserRuntimeDelivery="REQUIRED_PENDING_STAGE")
        with self.assertRaisesRegex(ValueError, "incomplete"):
            verify(self.root, SOURCE)

    def test_installed_receipt_must_match_portable_bytes(self):
        files = self.stage()
        installed = self.root.parent / "installed"
        shutil.copytree(self.root, installed)
        self.assertEqual(verify(installed, SOURCE, self.build), len(files))
        (installed / "BrowserRuntime" / "libcef.dll").write_bytes(b"different")
        with self.assertRaisesRegex(ValueError, "payload mismatch"):
            verify(installed, SOURCE, self.build)

    def test_reject_missing_extra_and_bad_source(self):
        self.stage()
        with self.assertRaisesRegex(ValueError, "source mismatch"):
            verify(self.root, "b" * 40)
        extra = self.runtime / "unapproved.dll"
        extra.touch()
        with self.assertRaisesRegex(ValueError, "payload mismatch"):
            verify(self.root, SOURCE)
        extra.unlink()
        (self.runtime / "resources.pak").unlink()
        with self.assertRaisesRegex(ValueError, "payload missing"):
            verify(self.root, SOURCE)

    def test_reject_windows_path_aliases(self):
        files = self.stage()
        for name in ("locales\\outside.pak", "../outside", "aux.bin", "LIBCEF.DLL"):
            self.write_runtime({**files, name: "0" * 64})
            with self.assertRaisesRegex(ValueError, "Invalid"):
                verify(self.root, SOURCE)


if __name__ == "__main__":
    unittest.main()
