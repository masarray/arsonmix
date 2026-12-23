# SPDX-License-Identifier: AGPL-3.0-only
import json
import hashlib
import zipfile
from pathlib import Path
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from verify_browser_runtime_tree import SDK, NATIVE_SDK, REQUIRED, RECEIPT, RUNTIME_MANIFEST, digest, verify
from brave_source_archive import LEGACY_SCOPE, NETWORK_SCOPE, SCOPE, verify_archive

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

    def write_runtime(self, files, sdk=SDK):
        manifest = self.runtime / RUNTIME_MANIFEST
        manifest.write_text(json.dumps({"sourceCommit": SOURCE, "sdkSha256": sdk, "files": files,
            "workspaceReceipt": dict.fromkeys(RECEIPT, True)}), encoding="utf-8")
        self.write_build(browserRuntimeDelivery="VERIFIED",
                         browserRuntime={"sourceCommit": SOURCE, "sdkSha256": sdk, "manifestSha256": digest(manifest)})
        return files

    def test_native_security_pin_does_not_reinterpret_historic_runtime(self):
        files = self.stage()
        self.assertEqual(verify(self.root, SOURCE), len(files))
        with self.assertRaisesRegex(ValueError, "SDK hash mismatch"):
            verify(self.root, SOURCE, native_sdk=True)
        self.write_runtime(files, NATIVE_SDK)
        self.assertEqual(verify(self.root, SOURCE, native_sdk=True), len(files))
        with self.assertRaisesRegex(ValueError, "SDK hash mismatch"):
            verify(self.root, SOURCE)
        # Changing only the outer proof must not admit old inner SDK metadata.
        self.write_runtime(files, SDK)
        manifest = self.runtime / RUNTIME_MANIFEST
        self.write_build(browserRuntimeDelivery="VERIFIED", browserRuntime={
            "sourceCommit": SOURCE, "sdkSha256": NATIVE_SDK, "manifestSha256": digest(manifest)})
        with self.assertRaisesRegex(ValueError, "workspace evidence"):
            verify(self.root, SOURCE, native_sdk=True)

    def make_brave_archive(self, mutated=False, scope=SCOPE):
        sha = lambda b: hashlib.sha256(b).hexdigest()
        profile = {"schema": 2, "lists": []}
        entries, components = {}, {}
        for i, letter in enumerate("abcdefgh"):
            name = letter * 32 + ("-list.txt" if i < 7 else "-resources.json")
            data = ("official fixture " + letter).encode()
            entries[name] = data
            row = {"file": name, "sha256": sha(data)}
            components[name] = {"sha256": sha(data), "bytes": len(data), "version": "1.0.1"}
            if i < 7:
                profile["lists"].append(row)
            else:
                profile["resources"] = row
        entries["profile.json"] = json.dumps(profile).encode()
        entries["catalog.json"] = b"official fixture catalogue"
        profile_sha = sha(entries["profile.json"])
        receipt = {"schema": 1, "engine": "adblock-rust-0.13.7", "scope": scope,
                   "profileSha256": profile_sha, "catalogSha256": sha(entries["catalog.json"]),
                   "components": components, "publicReleaseAuthorized": False}
        entries["SOURCE_RECEIPT.json"] = json.dumps(receipt).encode()
        if mutated:
            entries["a" * 32 + "-list.txt"] = b"corrupted component"
        archive = self.runtime / "AD-FILTER-SOURCES.zip"
        with zipfile.ZipFile(archive, "w") as z:
            for name, content in entries.items():
                z.writestr(name, content)
        return archive, profile_sha

    def write_brave_runtime(self, files, archive, profile_sha):
        notices = self.runtime / "AD-FILTER-NOTICES.txt"
        notices.write_text("fixture notice")
        files.update({archive.name: digest(archive), notices.name: digest(notices)})
        self.write_runtime(files)
        manifest = self.runtime / RUNTIME_MANIFEST
        m = json.loads(manifest.read_text())
        m["workspaceReceipt"].update(adFilterBraveStandardProfile=True, adFilterTogglePreservedPcm=True)
        m["braveProfile"] = {"profileSha256": profile_sha, "sourceArchiveSha256": digest(archive), "scope": SCOPE}
        manifest.write_text(json.dumps(m))
        self.write_build(browserRuntimeDelivery="VERIFIED",
                         browserRuntime={"sourceCommit": SOURCE, "sdkSha256": SDK, "manifestSha256": digest(manifest)})

    def test_brave_receipt_scopes_are_exact_and_backward_compatible(self):
        self.stage()
        for scope in (SCOPE, NETWORK_SCOPE, LEGACY_SCOPE):
            archive, profile_sha = self.make_brave_archive(scope=scope)
            self.assertEqual(verify_archive(archive, profile_sha)["scope"], scope)
        archive, profile_sha = self.make_brave_archive(scope="unreviewed scope")
        with self.assertRaisesRegex(ValueError, "source receipt mismatch"):
            verify_archive(archive, profile_sha)

    def test_brave_profile_archive_exact_content_and_receipt(self):
        files = self.stage()
        archive, profile_sha = self.make_brave_archive()
        self.write_brave_runtime(files, archive, profile_sha)
        self.assertEqual(verify_archive(archive, profile_sha)["sourceArchiveSha256"], digest(archive))
        self.assertEqual(verify(self.root, SOURCE), len(files))
        with self.assertRaisesRegex(ValueError, "profile digest mismatch"):
            verify_archive(archive, "f" * 64)
        archive, profile_sha = self.make_brave_archive(mutated=True)
        # Even recomputing outer file/manifest hashes cannot admit altered component bytes.
        self.write_brave_runtime(files, archive, profile_sha)
        with self.assertRaisesRegex(ValueError, "component mismatch"):
            verify(self.root, SOURCE)

    def test_source_archive_without_standard_receipt_is_rejected(self):
        files = self.stage()
        archive, _ = self.make_brave_archive()
        self.write_runtime({**files, archive.name: digest(archive)})
        with self.assertRaisesRegex(ValueError, "Brave Standard"):
            verify(self.root, SOURCE)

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

