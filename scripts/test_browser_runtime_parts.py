# SPDX-License-Identifier: AGPL-3.0-only
import hashlib
import os
import subprocess
import tempfile
import unittest
import zipfile
from pathlib import Path

from browser_runtime_parts import assemble, package, write_json
from verify_browser_runtime_tree import RECEIPT, REQUIRED, RUNTIME_MANIFEST, SDK


class RuntimeParts(unittest.TestCase):
    def test_roundtrip_and_reject_damaged_parts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            def fixture(sha, bridge_bytes):
                image = root / sha
                runtime = image / "BrowserRuntime"
                files = {}
                for name in REQUIRED | {"locales/en-US.pak"}:
                    path = runtime / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    payload = bridge_bytes if name == "ArSonBrowser.dll" else name.encode()
                    path.write_bytes(payload)
                    files[name] = hashlib.sha256(payload).hexdigest()
                proof = write_json({"sourceCommit": sha, "sdkSha256": SDK, "files": files,
                                    "workspaceReceipt": dict.fromkeys(RECEIPT, True)})
                (runtime / RUNTIME_MANIFEST).write_bytes(proof)
                (image / "BUILD_PROVENANCE.json").write_bytes(write_json({
                    "sourceCommit": sha, "browserRuntimeDelivery": "VERIFIED",
                    "browserRuntime": {"sourceCommit": sha, "sdkSha256": SDK,
                                       "manifestSha256": hashlib.sha256(proof).hexdigest()},
                }))
                return image
            src1, src2 = "1" * 40, "2" * 40
            one, two = root / "one", root / "two"
            r1 = package(fixture(src1, b"first"), src1, one)
            r2 = package(fixture(src2, b"second"), src2, two)
            self.assertEqual(r1["cef"], r2["cef"])
            base, patch = one / r1["cef"]["name"], two / r2["bridge"]["name"]
            out = root / "new"
            assemble(base, patch, out, src2, r2["runtimeManifestSha256"])
            self.assertEqual((out / "ArSonBrowser.dll").read_bytes(), b"second")
            with self.assertRaises(ValueError):
                assemble(base, patch, out, src2, r2["runtimeManifestSha256"])
            self.assertEqual((out / "ArSonBrowser.dll").read_bytes(), b"second")
            if os.environ.get("ARSONMIX_TEST_POWERSHELL") == "1":
                cef = root / src1 / "BrowserRuntime"
                (cef / "debug.log").write_text("not part of runtime")
                helper = Path(__file__).with_name("assemble_browser_runtime_bridge.ps1")
                def run_ps(dest, manifest=r2["runtimeManifestSha256"]):
                    return subprocess.run(["pwsh", "-NoProfile", "-File", str(helper),
                                           "-TrustedCefDirectory", str(cef), "-BridgeZip", str(patch),
                                           "-OutputDirectory", str(dest), "-ExpectedSource", src2,
                                           "-ExpectedManifestSha256", manifest],
                                          capture_output=True, text=True)
                psout = root / "pwsh-output"
                result = run_ps(psout)
                self.assertEqual(result.returncode, 0, result.stderr)
                self.assertEqual((psout / "ArSonBrowser.dll").read_bytes(), b"second")
                self.assertFalse((psout / "debug.log").exists())
                self.assertNotEqual(run_ps(psout).returncode, 0)
                broken = root / "pwsh-broken"
                self.assertNotEqual(run_ps(broken, "f" * 64).returncode, 0)
                self.assertFalse(broken.exists())
                (cef / "libcef.dll").unlink()
                (cef / "libcef.dll").symlink_to(psout / "libcef.dll")
                self.assertNotEqual(run_ps(broken).returncode, 0)
                self.assertFalse(broken.exists())
                (cef / "libcef.dll").unlink()
                (cef / "libcef.dll").write_bytes(b"tampered")
                self.assertNotEqual(run_ps(broken).returncode, 0)
                self.assertFalse(broken.exists())

            bad = root / "bad.zip"
            for failure in ("extra", "digest", "wrong-manifest", "overlap", "traversal"):
                with zipfile.ZipFile(base) as original, zipfile.ZipFile(bad, "w") as altered:
                    for key in original.namelist():
                        altered.writestr(key, b"corrupt" if failure == "digest" and key.endswith("libcef.dll")
                                         else original.read(key))
                    if failure in ("extra", "overlap", "traversal"):
                        key = {"extra": "unexpected.txt", "overlap": "ArSonBrowser.dll",
                               "traversal": "../unsafe"}[failure]
                        altered.writestr("BrowserRuntime/" + key, b"forbidden")
                missing = root / "must-not-exist"
                with self.subTest(failure=failure), self.assertRaises(ValueError):
                    assemble(bad, patch, missing, src2, "f" * 64 if failure == "wrong-manifest" else r2["runtimeManifestSha256"])
                self.assertFalse(missing.exists())


if __name__ == "__main__":
    unittest.main()
