"""Strict offline release-catalog fixtures; never query GitHub in tests."""
import importlib.util
import tempfile
import unittest
from unittest.mock import patch
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location(
    "release_catalog", ROOT / "scripts/build_release_catalog.py")
mod = importlib.util.module_from_spec(spec)
spec.loader.exec_module(mod)


def asset(tag, name, size=3_000_000, digest="a" * 64):
    return {
        "name": name, "size": size, "state": "uploaded",
        "digest": "sha256:" + digest,
        "browser_download_url": f"https://github.com/masarray/arsonmix/releases/download/{tag}/{name}",
    }


def release(tag="v0.5.0-alpha.1", published="2026-11-08T00:46:00Z", suffixes=None):
    if suffixes is None:
        suffixes = [("Windows-x64-Setup.exe", "INSTALLER_PROVENANCE.json")]
    files = [asset(tag, "SHA256SUMS.txt", size=230)]
    for suffix, provenance in suffixes:
        files.append(asset(tag, f"ArSonMix-{tag}-{suffix}"))
        files.append(asset(tag, provenance, size=450))
    return dict(tag_name=tag, draft=False, prerelease=True,
                published_at=published, target_commitish="f" * 40, assets=files)


class ReleaseCatalogContract(unittest.TestCase):
    def test_release_dates_are_per_platform_and_hydrated_as_semantic_time(self):
        r = release(suffixes=[
            ("Windows-x64-Setup.exe", "INSTALLER_PROVENANCE.json"),
            ("Linux-x86_64.tar.gz", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
        ])
        mac = next(a for a in r["assets"] if a["name"].endswith(".dmg"))
        mac.update(created_at="2026-11-08T18:00:01Z", updated_at="2026-11-08T18:02:01Z")
        result = mod.catalog([r])
        self.assertEqual(result["platforms"]["windows"]["publishedAt"], r["published_at"])
        self.assertEqual(result["platforms"]["macos"]["publishedAt"], mac["updated_at"])
        html = (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        rendered = mod.hydrate_landing(html, result)
        self.assertIn('datetime="2026-11-08T18:02:01Z">Released 8 Nov 2026 · 18:02 UTC</time>', rendered)
        self.assertEqual(mod.format_release_date(mac["updated_at"], indonesia=True), "Rilis 9 Nov 2026 · 01:02 WIB")
        self.assertIsNone(mod.catalog([{**r, "published_at": "2026-02-31T00:00:00Z"}])["platforms"]["macos"])

    def test_actual_windows_alpha_is_not_a_fake_three_platform_release(self):
        output = mod.catalog([release()])
        self.assertEqual(output["schemaVersion"], 1)
        self.assertEqual(output["platforms"]["windows"]["tag"], "v0.5.0-alpha.1")
        self.assertIsNone(output["platforms"]["linux"])
        self.assertIsNone(output["platforms"]["macos"])

    def test_app_downloads_count_packages_not_people_or_sidecars(self):
        r = release()
        tag = r["tag_name"]
        r["assets"][1]["download_count"] = 1234
        r["assets"].append(dict(r["assets"][1]))  # duplicate receipt
        for suffix, count in [("Windows-x64-Portable.zip", 11),
                              ("Windows-x64-BrowserRuntime.zip", 90)]:
            r["assets"].append({**asset(tag, f"ArSonMix-{tag}-{suffix}"),
                                "download_count": count})
        r["assets"][0]["download_count"] = 900
        hidden = {**r, "draft": True}
        self.assertEqual(mod.catalog([r, hidden])["appDownloads"], 1245)
        html = (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        rendered = mod.hydrate_landing(html, mod.catalog([r]))
        self.assertIn('<strong data-download-count>1,245</strong>', rendered)
        self.assertIn('id="download-stat" hidden', mod.hydrate_landing(html, mod.catalog([])))

    def test_storefront_placeholders_accept_copy_edits_but_reject_duplicate_slots(self):
        html = (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        changed = (html.replace("Checking package…", "Please wait &amp; try later.")
                   .replace("Checking download…", "Wait for your download.")
                   .replace("Checking downloads…", "Please wait for downloads."))
        verified = mod.catalog([release()])
        rendered = mod.hydrate_landing(changed, verified)
        self.assertIn("Ready to download · Windows v0.5.0-alpha.1", rendered)
        self.assertIn("Download Windows installer", rendered)
        slot = '<div class="os-note" data-release-note>Wait for your download.</div>'
        with self.assertRaisesRegex(ValueError, "Landing template slot changed"):
            mod.hydrate_landing(changed.replace(slot, slot * 2, 1), verified)

    def test_windows_beta8_exact_setup_advances_only_after_publication(self):
        beta7 = release("v0.5.0-beta.7", "2026-12-18T09:26:00Z")
        beta8 = release("v0.5.0-beta.8", "2026-12-21T05:00:00Z")
        beta8["target_commitish"] = "73bf4fafe67c4d51a89259c2a6efad0b3c483ff2"
        beta8["assets"][1]["digest"] = (
            "sha256:729309276486884e54ac3481b3b49bf2f6718c3246fc8eb5aec91f1bfcf493f5"
        )
        earlier = release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
        ])
        staged = mod.catalog([beta7, {**beta8, "draft": True}, earlier])
        self.assertEqual(staged["platforms"]["windows"]["tag"], beta7["tag_name"])
        public = mod.catalog([beta8, earlier, beta7])
        self.assertEqual(public["platforms"]["windows"]["tag"], beta8["tag_name"])
        for platform in ("linux", "macos"):
            self.assertEqual(public["platforms"][platform], staged["platforms"][platform])
        rendered = mod.hydrate_landing(
            (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>"), public)
        self.assertIn(beta8["assets"][1]["browser_download_url"], rendered)
        self.assertNotIn(beta7["assets"][1]["browser_download_url"], rendered)

    def test_windows_beta9_exact_setup_advances_only_after_publication(self):
        beta8 = release("v0.5.0-beta.8", "2026-12-21T05:00:00Z")
        beta9 = release("v0.5.0-beta.9", "2026-12-21T22:30:00Z")
        beta9["target_commitish"] = "75619118d4d474f488513c0a32f212b9661bf278"
        beta9["assets"][1]["digest"] = (
            "sha256:724fd87562e18827b6bab02b7bfe50b7d4dd3f0ed4da47cb0e24c5951f6a977e"
        )
        earlier = release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
        ])
        staged = mod.catalog([beta8, {**beta9, "draft": True}, earlier])
        self.assertEqual(staged["platforms"]["windows"]["tag"], beta8["tag_name"])
        public = mod.catalog([beta9, earlier, beta8])
        self.assertEqual(public["platforms"]["windows"]["tag"], beta9["tag_name"])
        for platform in ("linux", "macos"):
            self.assertEqual(public["platforms"][platform], staged["platforms"][platform])
        rendered = mod.hydrate_landing(
            (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>"), public)
        self.assertIn(beta9["assets"][1]["browser_download_url"], rendered)
        self.assertNotIn(beta8["assets"][1]["browser_download_url"], rendered)

    def test_windows_beta10_numeric_order_and_exact_public_setup(self):
        beta9 = release("v0.5.0-beta.9", "2026-12-23T01:00:00Z")
        beta10 = release("v0.5.0-beta.10", "2026-12-22T23:00:00Z")
        beta10["target_commitish"] = "a09af5e4a34ecaecb6b2c5d4e83d942b65e48799"
        beta10["assets"][1]["digest"] = (
            "sha256:3db147883a0fdfb53720fe4a73ded6af84d93cd5d229016ba10957c00a5f36b6"
        )
        earlier = release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
        ])
        staged = mod.catalog([beta9, {**beta10, "draft": True}, earlier])
        self.assertEqual(staged["platforms"]["windows"]["tag"], beta9["tag_name"])
        public = mod.catalog([beta10, earlier, beta9])
        self.assertEqual(public["platforms"]["windows"]["tag"], beta10["tag_name"])
        for platform in ("linux", "macos"):
            self.assertEqual(public["platforms"][platform], staged["platforms"][platform])
        rendered = mod.hydrate_landing(
            (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>"), public)
        self.assertIn(beta10["assets"][1]["browser_download_url"], rendered)
        self.assertNotIn(beta9["assets"][1]["browser_download_url"], rendered)

    def test_windows_beta11_numeric_order_and_exact_public_setup(self):
        beta10 = release("v0.5.0-beta.10", "2026-12-23T01:00:00Z")
        beta11 = release("v0.5.0-beta.11", "2026-12-22T23:00:00Z")
        beta11["target_commitish"] = "0fb1153ba2e01e0d08ba94efa551faa36a7450fd"
        beta11["assets"][1]["digest"] = (
            "sha256:a8781a865e940492ced6c5c413002c980892c1645583b1be5cdc906c2803aa5f"
        )
        earlier = release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
        ])
        staged = mod.catalog([beta10, {**beta11, "draft": True}, earlier])
        self.assertEqual(staged["platforms"]["windows"]["tag"], beta10["tag_name"])
        public = mod.catalog([beta11, earlier, beta10])
        self.assertEqual(public["platforms"]["windows"]["tag"], beta11["tag_name"])
        for platform in ("linux", "macos"):
            self.assertEqual(public["platforms"][platform], staged["platforms"][platform])
        rendered = mod.hydrate_landing(
            (ROOT / "site/index.html").read_text(encoding="utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>"), public)
        self.assertIn(beta11["assets"][1]["browser_download_url"], rendered)
        self.assertNotIn(beta10["assets"][1]["browser_download_url"], rendered)

    def test_latest_per_platform_and_no_silent_fallback_from_newer_other_os(self):
        old = release("v0.5.0-alpha.2", "2026-11-08T01:00:00Z",
                      [("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
                       ("macOS-universal.dmg", "MACOS_PROVENANCE.json")])
        new = release("v0.5.0-alpha.3", "2026-11-08T02:00:00Z")
        output = mod.catalog([old, new])["platforms"]
        self.assertEqual(output["windows"]["tag"], "v0.5.0-alpha.3")
        self.assertEqual(output["linux"]["tag"], "v0.5.0-alpha.2")
        self.assertEqual(output["macos"]["tag"], "v0.5.0-alpha.2")

    def test_reject_draft_forged_hash_moving_tag_unsafe_url_missing_provenance(self):
        a = release()
        a["draft"] = True
        self.assertIsNone(mod.catalog([a])["platforms"]["windows"])
        b = release()
        b["assets"][1]["digest"] = "sha256:" + "z" * 64
        self.assertIsNone(mod.catalog([b])["platforms"]["windows"])
        c = release()
        c["target_commitish"] = "main"
        self.assertIsNone(mod.catalog([c])["platforms"]["windows"])
        d = release()
        d["assets"][1]["browser_download_url"] = "https://example.com/not-an-arsonmix-binary"
        self.assertIsNone(mod.catalog([d])["platforms"]["windows"])
        e = release()
        e["assets"].pop()
        self.assertIsNone(mod.catalog([e])["platforms"]["windows"])
        f = release()
        f["assets"][1]["name"] = f"ArSonMix-{f['tag_name']}-Windows-x64-FAT-UNQUALIFIED.zip"
        self.assertIsNone(mod.catalog([f])["platforms"]["windows"])

    def test_missing_checksum_or_duplicate_asset_is_not_promoted(self):
        a = release()
        a["assets"].pop(0)
        self.assertIsNone(mod.catalog([a])["platforms"]["windows"])
        b = release()
        b["assets"].append(dict(b["assets"][1]))
        self.assertIsNone(mod.catalog([b])["platforms"]["windows"])

    def test_no_release_and_malformed_api_fail_closed(self):
        self.assertEqual(mod.catalog([])["platforms"],
                         {"windows": None, "linux": None, "macos": None})
        with self.assertRaises(ValueError):
            mod.catalog({"releases": []})


    def test_installer_zip_first_with_verified_exe_fallback(self):
        tag = "v0.5.0-alpha.5"
        r = release(tag)
        r["assets"].append(asset(tag, f"ArSonMix-{tag}-Windows-x64-Setup.zip"))
        chosen = mod.catalog([r])["platforms"]["windows"]
        self.assertEqual(chosen["name"], f"ArSonMix-{tag}-Windows-x64-Setup.zip")
        r["assets"] = [a for a in r["assets"]
                       if not a["name"].endswith("Windows-x64-Setup.zip")]
        fallback = mod.catalog([r])["platforms"]["windows"]
        self.assertTrue(fallback["name"].endswith("Windows-x64-Setup.exe"))

    def test_version_order_beats_late_publication_of_old_build(self):
        early = release("v0.5.0-alpha.5", "2026-11-08T02:00:00Z")
        late = release("v0.5.0-alpha.4", "2026-11-09T00:00:00Z")
        result = mod.catalog([late, early])["platforms"]["windows"]
        self.assertEqual(result["tag"], "v0.5.0-alpha.5")

    def test_public_beta_replaces_alpha_and_uses_beta_label(self):
        tag = "v0.5.0-beta.1"
        staged = release(tag, suffixes=[("Windows-x64-Setup.zip", "INSTALLER_PROVENANCE.json")])
        alpha = release("v0.5.0-alpha.34")
        html = (ROOT / "site/index.html").read_text("utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        staged["draft"] = True
        self.assertIn("Windows v0.5.0-alpha.34", mod.hydrate_landing(html, mod.catalog([alpha, staged])))
        staged["draft"] = False
        rendered = mod.hydrate_landing(html, mod.catalog([alpha, staged]))
        self.assertIn(f"Windows {tag}", rendered)
        self.assertIn(f"/{tag}/ArSonMix-{tag}-Windows-x64-Setup.zip", rendered)
        self.assertIn("Public beta", rendered)
        self.assertNotIn("Alpha preview", rendered)

    def test_invalid_zip_cannot_displace_verified_exe(self):
        tag = "v0.5.0-alpha.5"
        r = release(tag)
        r["assets"].append(asset(tag, f"ArSonMix-{tag}-Windows-x64-Setup.zip"))
        for a in r["assets"]:
            if a["name"].endswith("Windows-x64-Setup.zip"):
                a["digest"] = "sha256:invalid"
        chosen = mod.catalog([r])["platforms"]["windows"]
        self.assertTrue(chosen["name"].endswith("Windows-x64-Setup.exe"))


    def test_build_time_landing_cards_use_exact_verified_catalog(self):
        html = (ROOT / "site/index.html").read_text("utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        older = release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.tar.gz", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json")])
        newer = release("v0.5.0-alpha.26", suffixes=[
            ("Windows-x64-Setup.zip", "INSTALLER_PROVENANCE.json")])
        selected = mod.catalog([older, newer])
        rendered = mod.hydrate_landing(html, selected)
        self.assertIn("Windows v0.5.0-alpha.26", rendered)
        self.assertIn("Linux v0.5.0-alpha.5", rendered)
        self.assertIn("macOS v0.5.0-alpha.5", rendered)
        self.assertEqual(rendered.count("data-release-sha256="), 3)
        self.assertEqual(rendered.count('class="os-card is-available"'), 3)
        self.assertEqual(rendered.count("https://github.com/masarray/arsonmix/releases/download/"), 3)
        self.assertIn("data-link-label>Download installer ZIP", rendered)
        self.assertNotIn("NOT PUBLISHED", rendered)
        self.assertNotIn("Native Linux release is not yet published", rendered)
        self.assertEqual(html.count('data-platform="'), 3)
        self.assertNotIn("releases/download/", html, "Do not hardcode links in editable source")

    def test_build_time_landing_rejects_tampered_or_missing_platform_assets(self):
        html = (ROOT / "site/index.html").read_text("utf-8").replace(mod.WINDOWS_HOLD_MARKER, "<body>").replace(mod.WINDOWS_MIN_MARKER, "<body>")
        approved = mod.catalog([release("v0.5.0-alpha.26")])
        rendered = mod.hydrate_landing(html, approved)
        self.assertEqual(rendered.count("data-release-sha256="), 1)
        self.assertEqual(rendered.count('data-release-link href="#download"'), 2)
        self.assertIn("CHECKING", rendered)
        approved["platforms"]["windows"]["url"] = "https://attacker.invalid/Setup.exe"
        with self.assertRaisesRegex(ValueError, "Unverified download"):
            mod.hydrate_landing(html, approved)
        with self.assertRaisesRegex(ValueError, "Incomplete platform catalog"):
            mod.hydrate_landing(html, {"schemaVersion": 1, "platforms": {"windows": None}})
        with self.assertRaisesRegex(ValueError, "exactly one source card"):
            mod.hydrate_landing(html.replace('data-platform="windows"', 'data-platform="obsolete"'),
                                    mod.catalog([]))



    def test_active_site_hold_suppresses_windows_even_with_valid_older_release(self):
        html = (ROOT / "site/index.html").read_text("utf-8")
        html = html.replace(mod.WINDOWS_MIN_MARKER, mod.WINDOWS_HOLD_MARKER)
        self.assertIn(mod.WINDOWS_HOLD_MARKER, html)
        releases = [release(), release("v0.5.0-alpha.5", suffixes=[
            ("Linux-x86_64.tar.gz", "LINUX_PROVENANCE.json"),
            ("macOS-universal.dmg", "MACOS_PROVENANCE.json")])]
        verified = mod.catalog(releases)
        self.assertIsNotNone(verified["platforms"]["windows"])
        held = mod.site_catalog(verified, html)
        self.assertIsNone(held["platforms"]["windows"])
        self.assertIsNotNone(held["platforms"]["linux"])
        rendered = mod.hydrate_landing(html, verified)
        self.assertIn("SECURITY HOLD", rendered)
        self.assertNotIn(verified["platforms"]["windows"]["url"], rendered)
        self.assertIn(verified["platforms"]["linux"]["url"], rendered)
        self.assertIn(verified["platforms"]["macos"]["url"], rendered)

    def test_beta13_custody_verifier_rejects_modified_archive_and_receipts(self):
        # Publication uses the immutable candidate rather than a reconstructed Setup.
        receipt_spec = importlib.util.spec_from_file_location(
            "verify_beta13_receipt", ROOT / "scripts/verify_native_beta13_receipt.py")
        receipt = importlib.util.module_from_spec(receipt_spec)
        receipt_spec.loader.exec_module(receipt)
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder) / "unqualified.zip"
            candidate.write_bytes(b"not the qualified archive")
            with self.assertRaisesRegex(ValueError, "archive SHA-256 mismatch"):
                receipt.verify(candidate)
        # A textual truth value cannot stand in for a tested boolean receipt.
        with self.assertRaisesRegex(ValueError, "preservedUserFiles"):
            receipt.require_equal({"preservedUserFiles": "true"},
                                  {"preservedUserFiles": True}, "Migration")
        # An unverified draft may not replace the publicly downloadable Beta.12.
        old = release("v0.5.0-beta.12")
        old["assets"][1]["digest"] = "sha256:06ca42a0eca4db8eb4f49f424984e705fcab0f000297414a94b7ee5d53f8b50e"
        new = release("v0.5.0-beta.13")
        new["draft"] = True
        new["assets"][1]["digest"] = "sha256:" + receipt.PIN["setup"]
        self.assertEqual(mod.catalog([new, old])["platforms"]["windows"]["tag"],
                         "v0.5.0-beta.12")

    def test_beta14_custody_verifier_rejects_modified_archive_and_receipts(self):
        # Publication uses the immutable candidate rather than a reconstructed Setup.
        receipt_spec = importlib.util.spec_from_file_location(
            "verify_beta14_receipt", ROOT / "scripts/verify_native_beta14_receipt.py")
        receipt = importlib.util.module_from_spec(receipt_spec)
        receipt_spec.loader.exec_module(receipt)
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder) / "unqualified.zip"
            candidate.write_bytes(b"not the qualified archive")
            with self.assertRaisesRegex(ValueError, "archive SHA-256 mismatch"):
                receipt.verify(candidate)
        # A textual truth value cannot stand in for a tested boolean receipt.
        with self.assertRaisesRegex(ValueError, "preservedUserFiles"):
            receipt.require_equal({"preservedUserFiles": "true"},
                                  {"preservedUserFiles": True}, "Migration")
        # An unverified draft may not replace the publicly downloadable Beta.13.
        old = release("v0.5.0-beta.13")
        old["assets"][1]["digest"] = "sha256:4350b8beaffb38e4101d34723812a5cf0872205505ebe5cdab1b5e4a60bad1e9"
        new = release("v0.5.0-beta.14")
        new["draft"] = True
        new["assets"][1]["digest"] = "sha256:" + receipt.PIN["setup"]
        self.assertEqual(mod.catalog([new, old])["platforms"]["windows"]["tag"],
                         "v0.5.0-beta.13")

    def test_beta15_custody_verifier_rejects_modified_archive_and_receipts(self):
        # Publication uses the immutable candidate rather than a reconstructed Setup.
        receipt_spec = importlib.util.spec_from_file_location(
            "verify_beta15_receipt", ROOT / "scripts/verify_native_beta15_receipt.py")
        receipt = importlib.util.module_from_spec(receipt_spec)
        receipt_spec.loader.exec_module(receipt)
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder) / "unqualified.zip"
            candidate.write_bytes(b"not the qualified archive")
            with self.assertRaisesRegex(ValueError, "archive SHA-256 mismatch"):
                receipt.verify(candidate)
        # A textual truth value cannot stand in for a tested boolean receipt.
        with self.assertRaisesRegex(ValueError, "preservedUserFiles"):
            receipt.require_equal({"preservedUserFiles": "true"},
                                  {"preservedUserFiles": True}, "Migration")
        # An unverified draft may not replace the publicly downloadable Beta.14.
        old = release("v0.5.0-beta.14")
        old["assets"][1]["digest"] = "sha256:24542d6c660c3eee1098cc074ef4706a1bac02f0f8f38c5631631f2409c7bf01"
        new = release("v0.5.0-beta.15")
        new["draft"] = True
        new["assets"][1]["digest"] = "sha256:" + receipt.PIN["setup"]
        self.assertEqual(mod.catalog([new, old])["platforms"]["windows"]["tag"],
                         "v0.5.0-beta.14")

    def test_beta16_custody_verifier_rejects_modified_archive_and_receipts(self):
        # Publication uses the immutable candidate rather than a reconstructed Setup.
        receipt_spec = importlib.util.spec_from_file_location(
            "verify_beta16_receipt", ROOT / "scripts/verify_native_beta16_receipt.py")
        receipt = importlib.util.module_from_spec(receipt_spec)
        receipt_spec.loader.exec_module(receipt)
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder) / "unqualified.zip"
            candidate.write_bytes(b"not the qualified archive")
            with self.assertRaisesRegex(ValueError, "archive SHA-256 mismatch"):
                receipt.verify(candidate)
        # A textual truth value cannot stand in for a tested boolean receipt.
        with self.assertRaisesRegex(ValueError, "preservedUserFiles"):
            receipt.require_equal({"preservedUserFiles": "true"},
                                  {"preservedUserFiles": True}, "Migration")
        # An unverified draft may not replace the publicly downloadable Beta.15.
        old = release("v0.5.0-beta.15")
        old["assets"][1]["digest"] = "sha256:e849eb69701c45be1ef50ca0db60e0270e3ca4e63fe286fe49628b6a82f24807"
        new = release("v0.5.0-beta.16")
        new["draft"] = True
        new["assets"][1]["digest"] = "sha256:" + receipt.PIN["setup"]
        self.assertEqual(mod.catalog([new, old])["platforms"]["windows"]["tag"],
                         "v0.5.0-beta.15")

    def test_beta16_security_floor_never_falls_back_to_old_or_wrong_bytes(self):
        html = (ROOT / "site/index.html").read_text("utf-8")
        self.assertIn(mod.WINDOWS_MIN_MARKER, html)
        for tag in ("v0.5.0-beta.9", "v0.5.0-beta.10", "v0.5.0-beta.11", "v0.5.0-beta.12", "v0.5.0-beta.13", "v0.5.0-beta.14", "v0.5.0-beta.15", "v0.5.0-beta.16"):
            wrong = mod.catalog([release(tag)])
            self.assertIsNone(mod.site_catalog(wrong, html)["platforms"]["windows"])
            self.assertNotIn(wrong["platforms"]["windows"]["url"], mod.hydrate_landing(html, wrong))
        exact = release(mod.WINDOWS_MIN_RELEASE)
        exact["assets"][1]["digest"] = "sha256:" + mod.BETA16_SETUP_SHA
        public = mod.catalog([exact, release("v0.5.0-beta.11")])
        self.assertEqual(mod.site_catalog(public, html)["platforms"]["windows"]["sha256"], mod.BETA16_SETUP_SHA)
        self.assertIn(public["platforms"]["windows"]["url"], mod.hydrate_landing(html, public))

    def test_beta14_native_ports_disclose_runtime_and_preview_scope(self):
        html = (ROOT / "site/index.html").read_text("utf-8")
        r = release("v0.5.0-beta.14", suffixes=[("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        current = release(mod.WINDOWS_MIN_RELEASE)
        current["assets"][1]["digest"] = "sha256:" + mod.BETA16_SETUP_SHA
        combined = mod.site_catalog(mod.catalog([current, r]), html)
        self.assertEqual(combined["platforms"]["windows"]["tag"], "v0.5.0-beta.16")
        for platform in ("linux", "macos"):
            self.assertEqual(combined["platforms"][platform]["tag"], "v0.5.0-beta.14")
        rendered = mod.hydrate_landing(html, combined)
        self.assertIn("Native preview · Ubuntu 24.04 · Extract and open", rendered)
        self.assertIn("Native preview · macOS 13.3+ target · Not notarized", rendered)
        self.assertIn("built-in Browser and some Windows features are not available", rendered)

    def test_beta16_native_ports_disclose_runtime_and_preview_scope(self):
        html = (ROOT / "site/index.html").read_text("utf-8")
        r = release("v0.5.0-beta.16", suffixes=[("Windows-x64-Setup.exe","INSTALLER_PROVENANCE.json"), ("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        r["assets"][1]["digest"] = "sha256:" + mod.BETA16_SETUP_SHA
        combined = mod.site_catalog(mod.catalog([r]), html)
        self.assertEqual(combined["platforms"]["windows"]["tag"], "v0.5.0-beta.16")
        for platform in ("linux", "macos"):
            self.assertEqual(combined["platforms"][platform]["tag"], "v0.5.0-beta.16")
        rendered = mod.hydrate_landing(html, combined)
        self.assertIn("Native preview · Ubuntu 24.04 · Extract and open", rendered)
        self.assertIn("Native preview · macOS 13.3+ target · Not notarized", rendered)
        self.assertIn("built-in Browser and some Windows features are not available", rendered)

    def test_beta17_native_only_catalog_preserves_windows_and_requires_each_port_receipt(self):
        tag = "v0.5.0-beta.17"
        r = release(tag, suffixes=[("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        r["target_commitish"] = "4105366b03eb4f3070d473c81cc837e4d79c35d4"
        r["assets"] = r["assets"][1:]
        for p, label in (("linux","Linux"), ("macos","macOS")):
            r["assets"].extend((asset(tag, f"SHA256SUMS-{label}.txt", size=230), asset(tag, f"RELEASE_TRUST-{p}.json", size=450)))
        windows = release("v0.5.0-beta.16")
        windows["assets"][1]["digest"] = "sha256:" + mod.BETA16_SETUP_SHA
        both = mod.catalog([r, windows])
        self.assertEqual(both["platforms"]["windows"]["tag"], "v0.5.0-beta.16")
        for platform in ("linux", "macos"):
            self.assertEqual(both["platforms"][platform]["tag"], tag)
        self.assertIn("Not notarized", mod.hydrate_landing((ROOT / "site/index.html").read_text("utf-8"), both))
        r["assets"] = [a for a in r["assets"] if a["name"] != "RELEASE_TRUST-macos.json"]
        partial = mod.catalog([r, windows])
        self.assertIsNone(partial["platforms"]["macos"])
        self.assertEqual(partial["platforms"]["linux"]["tag"], tag)
        r["target_commitish"] = "f"*40
        self.assertIsNone(mod.catalog([r, windows])["platforms"]["linux"])

    def test_beta18_custody_verifier_rejects_modified_archives_and_receipts(self):
        receipt_spec = importlib.util.spec_from_file_location(
            "verify_beta18_receipt", ROOT / "scripts/verify_native_beta18_receipt.py")
        receipt = importlib.util.module_from_spec(receipt_spec)
        receipt_spec.loader.exec_module(receipt)
        with tempfile.TemporaryDirectory() as folder:
            candidate = Path(folder) / "unqualified.zip"
            candidate.write_bytes(b"not the qualified archive")
            with self.assertRaisesRegex(ValueError, "archive SHA-256 mismatch"):
                receipt.verify(candidate)
            with self.assertRaisesRegex(ValueError, "FX evidence archive digest mismatch"):
                receipt.verify_fx(candidate)
        with self.assertRaisesRegex(ValueError, "preservedUserFiles"):
            receipt.require_equal({"preservedUserFiles": "true"},
                                  {"preservedUserFiles": True}, "Migration")

    def test_beta18_synchronized_catalog_requires_exact_windows_and_native_receipts(self):
        tag = "v0.5.0-beta.18"
        r = release(tag, suffixes=[("Windows-x64-Setup.exe","INSTALLER_PROVENANCE.json"), ("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        r["target_commitish"] = "e69d917573330e4532c0375e8d79beec0e539538"
        r["assets"][1]["digest"] = "sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f"
        r["assets"].extend(asset(tag, name, size=450) for name in ("CORRESPONDING_SOURCE.json", "NATIVE_INSTALLER_MIGRATION.json", "RELEASE_CUSTODY.json"))
        for p, label in (("linux","Linux"), ("macos","macOS")):
            r["assets"].extend((asset(tag, f"SHA256SUMS-{label}.txt", size=230), asset(tag, f"RELEASE_TRUST-{p}.json", size=450)))
        both = mod.catalog([r])
        for platform in ("windows","linux","macos"):
            self.assertEqual(both["platforms"][platform]["tag"], tag)
        r["assets"] = [a for a in r["assets"] if a["name"] != "RELEASE_TRUST-macos.json"]
        partial = mod.catalog([r])
        self.assertIsNone(partial["platforms"]["macos"])
        self.assertEqual(partial["platforms"]["linux"]["tag"], tag)
        self.assertEqual(partial["platforms"]["windows"]["tag"], tag)
        r["assets"][1]["digest"] = "sha256:" + "f"*64
        self.assertIsNone(mod.catalog([r])["platforms"]["linux"])
        r["assets"][1]["digest"] = "sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f"
        r["target_commitish"] = "f"*40
        self.assertIsNone(mod.catalog([r])["platforms"]["windows"])

    def test_beta19_synchronized_catalog_requires_exact_windows_and_native_receipts(self):
        tag = "v0.5.0-beta.19"
        r = release(tag, suffixes=[("Windows-x64-Setup.exe","INSTALLER_PROVENANCE.json"), ("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        r["target_commitish"] = "f84d8953051905c51b3686507a317512fe02f84f"
        r["assets"][1]["digest"] = "sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc"
        r["assets"].extend(asset(tag, name, size=450) for name in ("CORRESPONDING_SOURCE.json", "NATIVE_INSTALLER_MIGRATION.json", "RELEASE_CUSTODY.json"))
        for p, label in (("linux","Linux"), ("macos","macOS")):
            r["assets"].extend((asset(tag, f"SHA256SUMS-{label}.txt", size=230), asset(tag, f"RELEASE_TRUST-{p}.json", size=450)))
        both = mod.catalog([r])
        for platform in ("windows","linux","macos"):
            self.assertEqual(both["platforms"][platform]["tag"], tag)
        r["assets"] = [a for a in r["assets"] if a["name"] != "RELEASE_TRUST-macos.json"]
        partial = mod.catalog([r])
        self.assertIsNone(partial["platforms"]["macos"])
        self.assertEqual(partial["platforms"]["linux"]["tag"], tag)
        self.assertEqual(partial["platforms"]["windows"]["tag"], tag)
        r["assets"][1]["digest"] = "sha256:" + "f"*64
        self.assertIsNone(mod.catalog([r])["platforms"]["linux"])
        r["assets"][1]["digest"] = "sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc"
        r["target_commitish"] = "f"*40
        self.assertIsNone(mod.catalog([r])["platforms"]["windows"])


    def test_beta20_synchronized_catalog_requires_exact_windows_and_native_receipts(self):
        tag = "v0.5.0-beta.20"
        r = release(tag, suffixes=[("Windows-x64-Setup.exe","INSTALLER_PROVENANCE.json"), ("Linux-x86_64.tar.gz","LINUX_PROVENANCE.json"), ("macOS-universal.dmg","MACOS_PROVENANCE.json")])
        r["target_commitish"] = "e097954190fc27fc5e437200efc12c635c8e9d0a"
        r["assets"][1]["digest"] = "sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0"
        r["assets"].extend(asset(tag, name, size=450) for name in ("CORRESPONDING_SOURCE.json", "NATIVE_INSTALLER_MIGRATION.json", "RELEASE_CUSTODY.json"))
        for p, label in (("linux","Linux"), ("macos","macOS")):
            r["assets"].extend((asset(tag, f"SHA256SUMS-{label}.txt", size=230), asset(tag, f"RELEASE_TRUST-{p}.json", size=450)))
        both = mod.catalog([r])
        for platform in ("windows","linux","macos"):
            self.assertEqual(both["platforms"][platform]["tag"], tag)
        r["assets"] = [a for a in r["assets"] if a["name"] != "RELEASE_TRUST-macos.json"]
        partial = mod.catalog([r])
        self.assertIsNone(partial["platforms"]["macos"])
        self.assertEqual(partial["platforms"]["linux"]["tag"], tag)
        self.assertEqual(partial["platforms"]["windows"]["tag"], tag)
        r["assets"][1]["digest"] = "sha256:" + "f"*64
        self.assertIsNone(mod.catalog([r])["platforms"]["linux"])
        r["assets"][1]["digest"] = "sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0"
        r["target_commitish"] = "f"*40
        self.assertIsNone(mod.catalog([r])["platforms"]["windows"])


    def test_publisher_does_not_replace_last_good_site_with_empty_catalog(self):
        with tempfile.TemporaryDirectory() as folder:
            fixture = Path(folder) / "releases.json"
            output = Path(folder) / "site" / "release-catalog.json"
            fixture.write_text("[]", encoding="utf-8")
            with patch("sys.argv", ["build_release_catalog.py", "--fixture", str(fixture),
                                    "--output", str(output)]):
                with self.assertRaisesRegex(ValueError, "No verified published"):
                    mod.main()
            self.assertFalse(output.exists())


if __name__ == "__main__":
    unittest.main()
