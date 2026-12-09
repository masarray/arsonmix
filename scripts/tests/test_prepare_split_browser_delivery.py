# SPDX-License-Identifier: AGPL-3.0-only
import json
from pathlib import Path
import sys
import tempfile
import unittest
import zipfile
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from prepare_split_browser_delivery import SHAPE, prepare
from release_trust_manifest import file_hash
from stage_verified_browser_component import stage
from verify_browser_runtime_tree import RECEIPT, REQUIRED, SDK, RUNTIME_MANIFEST

SHA = "9" * 40


class SplitBrowserPayload(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name) / "full"
        self.output = self.root.parent / "candidate"
        runtime = self.root / "BrowserRuntime"
        runtime.mkdir(parents=True)
        assets = {}
        for relative in REQUIRED | {"locales/en-US.pak"}:
            p = runtime / relative
            p.parent.mkdir(exist_ok=True)
            p.write_text(relative, encoding="utf-8")
            assets[relative] = file_hash(p)
        marker = runtime / RUNTIME_MANIFEST
        marker.write_text(json.dumps({"sourceCommit": SHA, "sdkSha256": SDK, "files": assets,
                                       "workspaceReceipt": dict.fromkeys(RECEIPT, True)}))
        exe = self.root / "Mixer.exe"
        exe.write_bytes(b"exact exe fixture")
        self.receipt = self.root / "BUILD_PROVENANCE.json"
        self.receipt.write_text(json.dumps({"sourceCommit": SHA, "executable": exe.name,
                                           "exeSha256": file_hash(exe), "runtimeDependency": "WEBVIEW2",
                                           "mixerPresentation": "WEBVIEW_DESKTOP_PRIMARY",
                                           "browserRuntimeDelivery": "VERIFIED",
                                           "browserRuntime": {"sourceCommit": SHA, "sdkSha256": SDK,
                                                              "manifestSha256": file_hash(marker)}}))

    def test_split_keeps_same_executable_and_binds_component(self):
        result = prepare(self.root, SHA, self.output)
        self.assertEqual(result["schema"], SHAPE)
        self.assertEqual(result["browser"]["sha256"], file_hash(self.output / result["browser"]["name"]))
        with zipfile.ZipFile(self.output / result["core"]["name"]) as core:
            self.assertEqual(core.read("Mixer.exe"), (self.root / "Mixer.exe").read_bytes())
            self.assertFalse(any(p.startswith("BrowserRuntime/") for p in core.namelist()))
            self.assertEqual(json.loads(core.read("BUILD_PROVENANCE.json"))["browserRuntimeDelivery"],
                             "EXTERNAL_COMPONENT_REQUIRED")
            self.assertEqual(json.loads(core.read("BROWSER_COMPONENT.json")), result["browser"])
        with zipfile.ZipFile(self.output / result["browser"]["name"]) as browser:
            self.assertTrue(all(p.startswith("BrowserRuntime/") for p in browser.namelist()))
            self.assertEqual(browser.read("BrowserRuntime/libcef.dll"),
                             (self.root / "BrowserRuntime" / "libcef.dll").read_bytes())
        self.assertEqual(json.loads(self.receipt.read_text())["browserRuntimeDelivery"], "VERIFIED")

    def test_detached_component_roundtrip_and_existing_install_unchanged(self):
        component = prepare(self.root, SHA, self.output)["browser"]
        archive = self.output / component["name"]
        destination = self.root.parent / "staged"
        kwargs = dict(source=SHA, digest=component["sha256"], size=component["bytes"],
                      manifest_digest=component["runtimeManifestSha256"])
        receipt = stage(archive, destination, **kwargs)
        self.assertEqual(receipt["runtimeFiles"], len(REQUIRED) + 1)
        self.assertEqual((destination / "BrowserRuntime/libcef.dll").read_bytes(),
                         (self.root / "BrowserRuntime/libcef.dll").read_bytes())
        with self.assertRaisesRegex(ValueError, "must be new"):
            stage(archive, destination, **kwargs)
        self.assertTrue((destination / "COMPONENT_ADMISSION.json").exists())

    def test_no_partial_runtime_after_wrong_identity_or_unsafe_archive(self):
        component = prepare(self.root, SHA, self.output)["browser"]
        archive = self.output / component["name"]
        destination = self.root.parent / "rejected"
        args = dict(source=SHA, digest=component["sha256"], size=component["bytes"],
                    manifest_digest=component["runtimeManifestSha256"])
        for overrides, cause in [
            ({"size": component["bytes"] - 1}, "size mismatch"),
            ({"digest": "1" * 64}, "SHA-256 mismatch"),
            ({"manifest_digest": "1" * 64}, "manifest hash mismatch"),
            ({"source": "1" * 40}, "Missing exact-source Browser workspace evidence"),
        ]:
            with self.subTest(cause=cause), self.assertRaisesRegex(ValueError, cause):
                stage(archive, destination, **(args | overrides))
            self.assertFalse(destination.exists())
        with zipfile.ZipFile(archive, "a") as z:
            z.writestr("BrowserRuntime/../unexpected.exe", b"not a runtime member")
        with self.assertRaisesRegex(ValueError, "Unsafe portable ZIP member"):
            stage(archive, destination, **(args | {"digest": file_hash(archive),
                                                   "size": archive.stat().st_size}))
        self.assertFalse(destination.exists())
        self.assertFalse((self.root.parent / "unexpected.exe").exists())

    def test_oversize_never_commits_output(self):
        with patch("prepare_split_browser_delivery.UPDATER_LIMIT", 16):
            with self.assertRaisesRegex(ValueError, "ceiling"):
                prepare(self.root, SHA, self.output)
        self.assertFalse(self.output.exists())

    def test_wrong_profile_or_tampered_runtime_fails(self):
        with self.assertRaisesRegex(ValueError, "source mismatch"):
            prepare(self.root, "8" * 40, self.output)
        (self.root / "BrowserRuntime" / "libcef.dll").write_bytes(b"changed")
        with self.assertRaisesRegex(ValueError, "payload mismatch"):
            prepare(self.root, SHA, self.output)


if __name__ == "__main__":
    unittest.main()
