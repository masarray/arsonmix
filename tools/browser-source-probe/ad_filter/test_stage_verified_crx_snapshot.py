# SPDX-License-Identifier: AGPL-3.0-only
import io
import json
from email.message import Message
import unittest
from pathlib import Path
from unittest.mock import MagicMock, patch
import zipfile

from stage_verified_crx_snapshot import encode_candidate, fetch_explicit_crx, official_crx_url, publish_candidate
import test_verify_brave_crx3 as crx_fixture
from verify_brave_crx3 import assemble_verified_snapshot, sha256

URL = "https://crxdownload.brave.com/crx/blobs/test-fixture.crx"


class FakeResponse:
    def __init__(self, body, url=URL, status=200, headers=()):
        self.body = io.BytesIO(body)
        self.status = status
        self.url = url
        self.headers = Message()
        for name, value in headers:
            self.headers.add_header(name, value)

    def geturl(self):
        return self.url

    def read1(self, limit):
        return self.body.read(limit)

    def __enter__(self):
        return self

    def __exit__(self, *args):
        return False


class CandidateQualificationTests(unittest.TestCase):
    def test_strict_url_allowlist(self):
        self.assertEqual(official_crx_url(URL), URL)
        for invalid in (
            URL + "?token=x", URL + "#x", URL.replace("https", "http"),
            URL.replace("brave.com", "brave.com.evil.test"),
            "https://user@crxdownload.brave.com/crx/blobs/test.crx",
            "https://crxdownload.brave.com/crx/blobs/../test.crx",
            "https://crxdownload.brave.com/crx/blobs/%2e%2e/test.crx",
            "https://crxdownload.brave.com:443/crx/blobs/test.crx",
            " " + URL, URL + "\n", URL + "/",
        ):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                official_crx_url(invalid)

    def test_bounded_download_fixture(self):
        opener = MagicMock()
        opener.open.return_value = FakeResponse(b"abcd", headers=(("Content-Length", "4"),))
        self.assertEqual(fetch_explicit_crx(URL, 4, opener), b"abcd")
        request = opener.open.call_args.args[0]
        self.assertEqual(request.full_url, URL)
        self.assertNotIn("Cookie", request.headers)
        self.assertNotIn("Authorization", request.headers)
        for response in (
            FakeResponse(b"abcde"), FakeResponse(b"ab", headers=(("Content-Length", "4"),)),
            FakeResponse(b"ab", headers=(("Content-Length", "5"),)),
            FakeResponse(b"ab", headers=(("Content-Length", "2"), ("Content-Length", "2"))),
            FakeResponse(b"ab", status=206), FakeResponse(b"ab", url=URL+"x"),
            FakeResponse(b"ab", headers=(("Content-Encoding", "gzip"),)),
        ):
            opener.open.return_value = response
            with self.assertRaises(ValueError):
                fetch_explicit_crx(URL, 4, opener)

    def test_archive_contains_exact_signed_proof_and_no_activation(self):
        # Reuse generated real RSA signing fixtures; no network/download.
        crx_fixture.CrxAdmissionTests.setUpClass()
        fixture = crx_fixture.CrxAdmissionTests()
        specs = [fixture.list_spec, fixture.resource_spec]
        crxs, floors = fixture.candidate(), fixture.floors()
        profile, payloads, receipt = assemble_verified_snapshot(specs, crxs, floors, floors)
        data = encode_candidate(b"test fixture catalog", profile, payloads, receipt, crxs)
        with zipfile.ZipFile(io.BytesIO(data)) as zf:
            report = json.loads(zf.read("SOURCE_RECEIPT.json"))
            self.assertFalse(report["productionAuthorized"])
            self.assertFalse(report["publicReleaseAuthorized"])
            self.assertEqual(report["profileSha256"], sha256(zf.read("profile.json")))
            for cid, raw in crxs.items():
                self.assertEqual(zf.read(f"crx3/{cid}.crx"), raw)
                self.assertEqual(report["crx3Sha256"][cid], sha256(raw))
            for name, raw in payloads.items():
                self.assertEqual(zf.read(name), raw)

    def test_publication_is_exclusive_and_atomic_call_order(self):
        # Publication order, failure cleanup and no replacement proven without
        # teaching tests to mutate any machine state. Native filesystem smoke
        # remains separate; no product active pointer is used.
        destination = Path("/fake/dir/new-candidate.zip")
        stream = MagicMock()
        stream.name = "/fake/dir/temp.tmp"
        stream.fileno.return_value = 123
        manager = MagicMock()
        manager.__enter__.return_value = stream
        calls = []
        with patch.object(Path, "exists", return_value=False), patch.object(Path, "is_symlink", return_value=False), \
             patch("stage_verified_crx_snapshot.tempfile.NamedTemporaryFile", return_value=manager), \
             patch("stage_verified_crx_snapshot.os.fsync", side_effect=lambda *a: calls.append("fsync")), \
             patch("stage_verified_crx_snapshot.os.link", side_effect=lambda *a: calls.append("link")), \
             patch.object(Path, "unlink", side_effect=lambda *a, **k: calls.append("cleanup")):
            stream.write.side_effect = lambda *a: calls.append("write")
            publish_candidate(destination, b"fixture")
        self.assertEqual(calls, ["write", "fsync", "link", "cleanup"])
        with patch.object(Path, "exists", return_value=True), \
             patch("stage_verified_crx_snapshot.tempfile.NamedTemporaryFile") as created:
            with self.assertRaises(ValueError):
                publish_candidate(destination, b"fixture")
            created.assert_not_called()
        with patch.object(Path, "exists", return_value=False), patch.object(Path, "is_symlink", return_value=False), \
             patch("stage_verified_crx_snapshot.tempfile.NamedTemporaryFile", return_value=manager), \
             patch("stage_verified_crx_snapshot.os.fsync"), \
             patch("stage_verified_crx_snapshot.os.link", side_effect=FileExistsError), \
             patch.object(Path, "unlink") as cleanup:
            with self.assertRaises(FileExistsError):
                publish_candidate(destination, b"fixture")
            cleanup.assert_called_once_with(missing_ok=True)


if __name__ == "__main__":
    unittest.main()
