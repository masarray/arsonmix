"""Test the escrow proof path with synthetic Windows assets and real CMS."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
import release_candidate_escrow as es

TAG = "v0.5.0-alpha.51"
SHA = "a" * 40
RUN = 123456

class EscrowTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)

    def artifacts(self):
        root = self.base / "release"
        root.mkdir()
        b, m, sums = es.layout("windows", TAG)
        gui = b"synthetic GUI data"
        exe = "ArSonMix.exe"
        sha = hashlib.sha256(gui).hexdigest()
        direct = root / b[0]
        direct.write_bytes(b"synthetic tested installer")
        with zipfile.ZipFile(root / b[1], "w") as z:
            z.write(direct, b[0])
        with zipfile.ZipFile(root / b[2], "w") as z:
            z.writestr(exe, gui)
        for name, data in zip(m, [
            dict(executable=exe, exeSha256=sha, sourceCommit=SHA),
            dict(installerSha256=es.file_hash(direct), guiSha256=sha, sourceCommit=SHA),
            dict(synthetic=True)
        ]):
            (root / name).write_text(json.dumps(data))
        (root / sums).write_text("".join(f"{es.file_hash(root / a)}  {a}\n" for a in b))
        (root / "RELEASE_TRUST-windows.json").write_text(json.dumps(es.calculate(root, "windows", TAG, SHA)))
        out = self.base / "payload.zip"
        with zipfile.ZipFile(out, "w") as z:
            for path in root.iterdir():
                z.write(path, path.name)
        return root, out

    def run_metadata(self):
        return dict(id=RUN, status="completed", conclusion="success", event="workflow_dispatch",
               display_title=f"ArSonMix protected release prepare {TAG} {SHA}", head_sha=SHA,
               head_branch=f"releases/alpha/{TAG}", path=es.WORKFLOW,
               repository={"full_name": es.REPO}, head_repository={"full_name": es.REPO})

    def test_accept_only_exact_successful_preparation(self):
        r = self.run_metadata()
        es.validate_preparation_run(r, TAG, SHA, RUN)
        for key, value in [("head_sha", "b" * 40), ("event", "push"),
            ("conclusion", "failure"), ("id", RUN + 1), ("path", ".github/workflows/other.yml"),
            ("head_repository", {"full_name": "test/fork"}), ("display_title", "compiled elsewhere")]:
            with self.subTest(key=key), self.assertRaises(ValueError):
                es.validate_preparation_run({**r, key: value}, TAG, SHA, RUN)

    def test_promotion_recovers_the_exact_prepared_files(self):
        root, payload = self.artifacts()
        receipt = es.write_receipt(root, payload, TAG, SHA, RUN)
        es.verify_receipt(receipt, payload, TAG, SHA, RUN)
        dest = self.base / "extracted"
        es.extract(payload, dest, TAG)
        self.assertEqual(es.calculate(dest, "windows", TAG, SHA, existing=True),
                         es.calculate(root, "windows", TAG, SHA, existing=True))
        self.assertEqual({p.name: es.file_hash(p) for p in dest.iterdir()},
                         {p.name: es.file_hash(p) for p in root.iterdir()})
        for change in [{"runId": RUN + 1}, {"sourceCommit": "b" * 40}, {"tag": "v0.5.0-alpha.50"}]:
            with self.assertRaises(ValueError):
                es.verify_receipt({**receipt, **change}, payload, TAG, SHA, RUN)
        with payload.open("ab") as f:
            f.write(b"wrong")
        with self.assertRaises(ValueError):
            es.verify_receipt(receipt, payload, TAG, SHA, RUN)

    def test_refuses_unsafe_or_extra_escrow_members(self):
        _, payload = self.artifacts()
        with zipfile.ZipFile(payload, "a") as z:
            z.writestr("../unexpected", b"bad")
        dest = self.base / "extracted"
        with self.assertRaises(ValueError):
            es.extract(payload, dest, TAG)
        self.assertFalse(dest.exists())

    @unittest.skipUnless(shutil.which("openssl"), "OpenSSL is required")
    def test_cms_roundtrip_two_distinct_test_recipients(self):
        root, payload = self.artifacts()
        receipt = es.write_receipt(root, payload, TAG, SHA, RUN)
        def openssl(*args):
            subprocess.run(["openssl", *args], cwd=self.base, check=True, capture_output=True)
        for who in ("owner", "publisher", "unrelated"):
            openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-subj", "/CN=" + who,
                "-days", "1", "-keyout", who + ".key", "-out", who + ".pem")
        openssl("cms", "-encrypt", "-aes256", "-binary", "-in", payload.name,
            "-outform", "DER", "-out", es.ENVELOPE, "owner.pem", "publisher.pem")
        for who in ("owner", "publisher"):
            opened = self.base / (who + ".zip")
            openssl("cms", "-decrypt", "-inform", "DER", "-binary", "-in", es.ENVELOPE,
                "-recip", who + ".pem", "-inkey", who + ".key", "-out", opened.name)
            es.verify_receipt(receipt, opened, TAG, SHA, RUN)
        with self.assertRaises(subprocess.CalledProcessError):
            openssl("cms", "-decrypt", "-inform", "DER", "-binary", "-in", es.ENVELOPE,
                "-recip", "unrelated.pem", "-inkey", "unrelated.key", "-out", "not-opened.zip")

if __name__ == "__main__":
    unittest.main()
