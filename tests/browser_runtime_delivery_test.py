# SPDX-License-Identifier: AGPL-3.0-only
"""Synthetic packaging regression; not runtime or audio evidence."""
import hashlib
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path

SCRIPT = Path(__file__).resolve().parents[1] / "scripts/stage_browser_workspace.py"
FLAGS = ("pass", "actualCefFrame", "pointerInput", "pcmCaptured", "resize",
         "hideShowSameProcess", "cleanExit", "jobLimits", "heartbeatStall",
         "forcedTreeExit", "micContinued", "sameProfileRestart", "zoomReadbackReset",
         "hiddenPcmContinued", "closeMicContinued", "closeTreeAndWorkerReaped")

class BrowserRuntimeDelivery(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.sdk, self.build, self.dist = (self.root / n for n in ("sdk", "build", "dist"))
        for d in (self.sdk, self.build, self.dist):
            d.mkdir()
        self.archive = self.root / "field.zip"
        self.receipt = self.root / "receipt.json"
        self.manifest = self.dist / "BUILD_PROVENANCE.json"
        self.write_receipt()
        self.write_manifest()
        for name, sdk_name in (("ArSonBrowser.exe", "Release/bootstrap.exe"),
                               ("libcef.dll", "Release/libcef.dll"),
                               ("icudtl.dat", "Resources/icudtl.dat"),
                               ("resources.pak", "Resources/resources.pak"),
                               ("locales/en-US.pak", "Resources/locales/en-US.pak")):
            for path in (self.build / name, self.sdk / sdk_name):
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(name.encode())
        (self.build / "ArSonBrowser.dll").write_bytes(b"fixture")
        (self.sdk / "LICENSE.txt").write_bytes(b"fixture licence")

    def write_manifest(self, pending=True):
        m = {"sourceCommit": "a"*40}
        if pending:
            m["browserRuntimeDelivery"] = "REQUIRED_PENDING_STAGE"
        self.manifest.write_text(json.dumps(m), encoding="utf-8")

    def write_receipt(self, missing=None):
        self.receipt.write_text(json.dumps({k: True for k in FLAGS if k != missing}), encoding="utf-8")

    def run_stage(self):
        return subprocess.run([sys.executable, str(SCRIPT), "--sdk", str(self.sdk),
            "--build", str(self.build), "--dist", str(self.dist), "--zip", str(self.archive),
            "--source", "a"*40, "--sdk-sha", "b"*64, "--receipt", str(self.receipt)],
            capture_output=True, text=True)

    def test_explicit_pending_contract_required(self):
        self.write_manifest(False)
        result = self.run_stage()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("staging contract", result.stderr)
        self.assertFalse(self.archive.exists())

    def test_fault_receipt_required(self):
        self.write_receipt("micContinued")
        self.assertNotEqual(self.run_stage().returncode, 0)
        self.assertFalse(self.archive.exists())

    def test_missing_runtime_rejected(self):
        (self.build / "libcef.dll").unlink()
        self.assertNotEqual(self.run_stage().returncode, 0)
        self.assertFalse(self.archive.exists())

    def test_incomplete_close_or_hide_proof_never_packages(self):
        for missing in ("hiddenPcmContinued", "closeMicContinued", "closeTreeAndWorkerReaped",
                        "sameProfileRestart", "heartbeatStall", "jobLimits"):
            with self.subTest(missing=missing):
                self.write_receipt(missing)
                self.assertNotEqual(self.run_stage().returncode, 0)
                self.assertFalse(self.archive.exists())
                self.assertFalse((self.dist / "BrowserRuntime").exists())

    def test_broker_retries_reuse_the_browser_audio_intent(self):
        # Source binding guard, not a replacement for the CEF runtime fixture.
        source = (SCRIPT.parents[1] / "src/browser/NativeBrowserWorkspace.h").read_text(encoding="utf-8")
        ensure = source.split("void ensureStarted(bool requestAudio=true)", 1)[1].split("void closeRuntime()", 1)[0]
        self.assertIn("if(!session.running()&&!session.reopenPending())", ensure)
        self.assertRegex(ensure, r"if\(requestAudio&&!audioIntentSent_\)\{[\s\S]*?"
                         r"session\.setPresentationMuted\(false\);\s*"
                         r"if\(onAudioStarted\)\{audioIntentSent_=true;onAudioStarted\(\);\}")
        self.assertIn("if(!started)return;", ensure)
        self.assertIn("panel_.showSavedPage(false);", source)
        self.assertIn("if(audioSessionActive()&&onAudioPrepare)onAudioPrepare();", source)
        self.assertIn("viewport.onInteraction=[this]{showSavedPage(true);};", source)
        self.assertEqual(source.count("if(onAudioRequested)onAudioRequested();"), 1)
        retry = source.split("void reloadPage()", 1)[1].split("void send(Action a)", 1)[0]
        self.assertIn("navigate(currentUrl.isNotEmpty()?currentUrl:address.getText());", retry)
        self.assertIn("ensureStarted();if(session.send(Action::navigate", source)
        self.assertIn("if(onAudioCancelled)onAudioCancelled();", source)

    def test_final_zip_contains_runtime_and_verified_manifest(self):
        result = self.run_stage()
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(self.archive) as z:
            manifest = json.loads(z.read("BUILD_PROVENANCE.json"))
            proof = z.read("BrowserRuntime/CEF_RUNTIME_PROVENANCE.json")
            self.assertEqual(manifest["browserRuntimeDelivery"], "VERIFIED")
            self.assertEqual(manifest["browserRuntime"]["manifestSha256"], hashlib.sha256(proof).hexdigest())
            for name, sha in json.loads(proof)["files"].items():
                self.assertEqual(hashlib.sha256(z.read("BrowserRuntime/" + name)).hexdigest(), sha)

if __name__ == "__main__":
    unittest.main()
