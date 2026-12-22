# SPDX-License-Identifier: AGPL-3.0-only
"""FactoryFX offline acceptance tests; never reach the Internet or require JUCE."""
import hashlib
import importlib.util
import json
import shutil
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location(
    "factoryfx_release_bundle", ROOT / "scripts/factoryfx_release_bundle.py")
bundle = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(bundle)
WATCH_SPEC = importlib.util.spec_from_file_location(
    "factoryfx_upstream_watch", ROOT / "scripts/factoryfx_upstream_watch.py")
watch = importlib.util.module_from_spec(WATCH_SPEC)
WATCH_SPEC.loader.exec_module(watch)


class BundleTests(unittest.TestCase):
    def setUp(self):
        self.work = tempfile.TemporaryDirectory()
        self.addCleanup(self.work.cleanup)
        self.root = Path(self.work.name)
        self.output = self.root / "dist"
        self.output.mkdir()
        self.notices = self.root / "notices"
        self.notices.mkdir()
        (self.notices / "arson-eq.txt").write_text(
            "Reviewed EQ redistributable notice; fixture only", encoding="utf-8")
        self.archive = self.root / "eq.zip"
        with zipfile.ZipFile(self.archive, "w") as z:
            z.writestr("VST3/ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3", b"fake-DSP-for-packager-test")
            z.writestr("VST3/ArSonEQ.vst3/Contents/Resources/moduleinfo.json", b"{}")
        self.approved = {
            "productId": "arson-eq", "version": "1.0.0", "releaseTag": "v1.0.0",
            "assetName": "ArSonEQ-Windows-x64-VST3.zip",
            "artifactSha256": hashlib.sha256(self.archive.read_bytes()).hexdigest(),
            "sourceRepo": "masarray/arson-eq", "sourceCommit": "a" * 40,
            "vst3ClassId": "b" * 32, "hostUniqueId": 12345,
            "licenseReview": "approved", "entitlementPolicy": "unrestricted",
            "hostQualification": "passed",
        }
        self.lock = self.root / "lock.json"
        self.save_lock(self.approved)

    def save_lock(self, *plugins):
        self.lock.write_text(
            json.dumps({"schemaVersion": 1, "plugins": list(plugins)}), encoding="utf-8")

    def test_empty_lock_keeps_existing_app_only_distribution(self):
        self.save_lock()
        self.assertEqual(bundle.read_lock(self.lock), [])
        bundle.stage([], self.output, self.notices)
        bundle.verify([], self.output, self.notices)
        self.assertFalse((self.output / "FactoryFX").exists())

    def test_license_and_host_qualification_are_hard_gates(self):
        for key, val in (("licenseReview", "pending"), ("hostQualification", "pending"),
                         ("artifactSha256", "0" * 63), ("hostUniqueId", "not-verified"),
                         ("sourceRepo", "another/repo")):
            p = dict(self.approved, **{key: val})
            self.save_lock(p)
            with self.subTest(key=key), self.assertRaises(ValueError):
                bundle.read_lock(self.lock)

    def test_duplicate_products_rejected(self):
        self.save_lock(self.approved, self.approved)
        with self.assertRaises(ValueError):
            bundle.read_lock(self.lock)

    def test_staged_directory_with_manifest_and_hashes_then_tamper(self):
        with patch.object(bundle, "download_release",
                          side_effect=lambda _p, target: shutil.copyfile(self.archive, target)):
            bundle.stage(bundle.read_lock(self.lock), self.output, self.notices)
        bundle.verify(bundle.read_lock(self.lock), self.output, self.notices)
        manifest = json.loads((self.output / "FactoryFX/factoryfx-manifest.json").read_text())
        self.assertEqual(manifest["distribution"], "engineering-partial")
        self.assertEqual(manifest["plugins"][0]["hostUniqueId"], 12345)
        target = self.output / "FactoryFX/ArSonEQ/ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3"
        target.write_bytes(b"tampered")
        with self.assertRaises(ValueError):
            bundle.verify(bundle.read_lock(self.lock), self.output, self.notices)

    def test_archive_rejects_traversal_duplicate_and_missing_module(self):
        for names in [
            ["VST3/ArSonEQ.vst3/Contents/../bad.vst3"],
            ["VST3/ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3"] * 2,
            ["VST3/ArSonEQ.vst3/Resources/info.json"],
        ]:
            p = self.root / "bad.zip"
            with zipfile.ZipFile(p, "w") as z:
                for name in names:
                    z.writestr(name, b"stub")
            with zipfile.ZipFile(p) as z, self.assertRaises(ValueError):
                bundle.zip_members(z, "ArSonEQ.vst3")

    def test_windows_zip_separators_do_not_weaken_path_gate(self):
        good = "ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3"
        with zipfile.ZipFile(self.root / "windows.zip", "w") as z:
            z.writestr(good.replace("/", "\\"), b"fixture")
        with zipfile.ZipFile(self.root / "windows.zip") as z:
            self.assertEqual(bundle.zip_members(z, "ArSonEQ.vst3")[0][1],
                             "Contents/x86_64-win/ArSonEQ.vst3")
        for names in ([good, good.replace("/", "\\")],
                      [r"C:\ArSonEQ.vst3\Contents\x86_64-win\ArSonEQ.vst3"],
                      [r"\\server\ArSonEQ.vst3\Contents\x86_64-win\ArSonEQ.vst3"],
                      [r"ArSonEQ.vst3\Contents\..\evil.vst3"],
                      [r"ArSonEQ.vst3\Contents\.\evil.vst3"],
                      [good, "ArSonEQ.vst3/Contents/CON.txt"],
                      [good, "ArSonEQ.vst3/Contents/bad."]):
            with zipfile.ZipFile(self.root / "unsafe.zip", "w") as z:
                for name in names:
                    z.writestr(name, b"fixture")
            with zipfile.ZipFile(self.root / "unsafe.zip") as z, self.assertRaises(ValueError):
                bundle.zip_members(z, "ArSonEQ.vst3")

    def test_single_versioned_wrapper_is_allowed_not_combined_roots(self):
        rel = "ArSonEQ.vst3/Contents/x86_64-win/ArSonEQ.vst3"
        with zipfile.ZipFile(self.root / "wrapper.zip", "w") as z:
            z.writestr("ArSonEQ-v1.0-Windows-x64/" + rel, b"fixture")
        with zipfile.ZipFile(self.root / "wrapper.zip") as z:
            self.assertEqual(bundle.zip_members(z, "ArSonEQ.vst3")[0][1],
                             "Contents/x86_64-win/ArSonEQ.vst3")
        for paths in ([rel, "other/ArSonEQ.vst3/Contents/Resources/moduleinfo.json"],
                      ["first/"+rel, "second/ArSonEQ.vst3/Contents/Resources/moduleinfo.json"],
                      ["foreign.vst3/"+rel]):
            with zipfile.ZipFile(self.root / "wrappers.zip", "w") as z:
                for path in paths:
                    z.writestr(path, b"fixture")
            with zipfile.ZipFile(self.root / "wrappers.zip") as z, self.assertRaises(ValueError):
                bundle.zip_members(z, "ArSonEQ.vst3")

    def test_known_legacy_kupik_flat_module_is_normalized_not_mixed(self):
        name = "ArSonKuPik.vst3"
        path = self.root / "flat.zip"
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("ArSonKuPik-v0.5.26/" + name, b"fixture")
        with zipfile.ZipFile(path) as z:
            self.assertEqual(bundle.zip_members(z, name)[0][1],
                             "Contents/x86_64-win/" + name)
        with zipfile.ZipFile(path, "w") as z:
            z.writestr(name, b"fixture")
            z.writestr(name + "/Contents/Resources/moduleinfo.json", b"{}")
        with zipfile.ZipFile(path) as z, self.assertRaisesRegex(ValueError, "mixed flat"):
            bundle.zip_members(z, name)
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("ArSonEQ.vst3", b"fixture")
        with zipfile.ZipFile(path) as z, self.assertRaises(ValueError):
            bundle.zip_members(z, "ArSonEQ.vst3")

    def test_extra_factory_file_is_rejected(self):
        with patch.object(bundle, "download_release",
                          side_effect=lambda _p, target: shutil.copyfile(self.archive, target)):
            bundle.stage(bundle.read_lock(self.lock), self.output, self.notices)
        (self.output / "FactoryFX" / "rogue.txt").write_text("not approved")
        with self.assertRaises(ValueError):
            bundle.verify(bundle.read_lock(self.lock), self.output, self.notices)


    def test_comp_plugin_archive_layout_excludes_standalone(self):
        with zipfile.ZipFile(self.root / "comp.zip", "w") as z:
            z.writestr("Plugin/ArSonComp.vst3/Contents/x86_64-win/ArSonComp.vst3",
                       b"mock-comp-PE")
            z.writestr("Standalone/ArSonComp.exe", b"NEVER SHIP")
        with zipfile.ZipFile(self.root / "comp.zip") as z:
            selected = bundle.zip_members(z, "ArSonComp.vst3")
        self.assertEqual(len(selected), 1)
        self.assertEqual(selected[0][1], "Contents/x86_64-win/ArSonComp.vst3")

    def test_current_lock_excludes_arson_eq_and_preserves_other_standard_modules(self):
        locked = bundle.read_lock(ROOT / "config/factoryfx-approved-releases.json")
        self.assertEqual([p["productId"] for p in locked], ["arson-comp", "arson-verb"])
        self.assertTrue(bundle.standard_ready(locked))
        self.assertEqual(bundle.distribution_for(locked), "production-two")
        self.assertEqual(bundle.stage_mode(locked), "standard-two")
        fixtures = {}
        for p in locked:
            pid = p["productId"]
            _, display, filename, _ = bundle.OWNED[pid]
            archive = self.root / (pid + ".zip")
            with zipfile.ZipFile(archive, "w") as z:
                z.writestr(f"VST3/{filename}/Contents/x86_64-win/{filename}", pid.encode())
            fixtures[pid] = archive
            (self.notices / (pid + ".txt")).write_text("Reviewed fixture", encoding="utf-8")
        with patch.object(bundle, "download_release",
                          side_effect=lambda p, target: shutil.copyfile(fixtures[p["productId"]], target)):
            bundle.stage(locked, self.output, self.notices, best_effort=True)
        bundle.verify(bundle.read_best_effort_report(locked, self.output), self.output, self.notices)
        self.assertFalse((self.output / "FactoryFX/ArSonEQ").exists())
        self.assertFalse((self.output / "FactoryFX/licenses/arson-eq.txt").exists())
        self.assertEqual(json.loads((self.output / "FactoryFX/factoryfx-manifest.json").read_text())["distribution"], "production-two")
        # Neither a supplier failure nor a stale EQ file may silently ship.
        stale = self.output / "FactoryFX/ArSonEQ/ArSonEQ.vst3"
        stale.parent.mkdir()
        stale.write_text("old fixture")
        with self.assertRaises(ValueError):
            bundle.verify(locked, self.output, self.notices)
        clean = self.root / "no-partial"
        with patch.object(bundle, "download_release", side_effect=OSError("unavailable")):
            with self.assertRaises(OSError):
                bundle.stage(locked, clean, self.notices, best_effort=True)
        self.assertFalse((clean / "FactoryFX").exists())

    def test_four_product_production_gate_and_full_atomic_staging(self):
        archives, releases = {}, []
        for pid in ("arson-eq", "arson-comp", "arson-verb", "arsonkupik-enhancer"):
            repo, display, filename, _category = bundle.OWNED[pid]
            archive = self.root / (pid + ".zip")
            with zipfile.ZipFile(archive, "w") as z:
                base = "Plugin" if pid == "arson-comp" else "VST3"
                z.writestr(f"{base}/{filename}/Contents/x86_64-win/{filename}",
                           pid.encode("ascii") + b"-DSP-test")
            archives[pid] = archive
            (self.notices / (pid + ".txt")).write_text(
                "Reviewed release fixture " + pid, encoding="utf-8")
            releases.append(dict(
                self.approved, productId=pid,
                sourceRepo="masarray/askp-vst" if pid == "arsonkupik-enhancer" else repo,
                assetName=display + "-Windows-x64-VST3.zip",
                artifactSha256=hashlib.sha256(archive.read_bytes()).hexdigest(),
                hostUniqueId=12345 + len(releases)))
        self.save_lock(*releases)
        locked = bundle.read_lock(self.lock)
        self.assertEqual(bundle.distribution_for(locked), "production-four")
        with patch.object(bundle, "download_release",
                          side_effect=lambda p, target: shutil.copyfile(archives[p["productId"]], target)):
            bundle.stage(locked, self.output, self.notices)
        bundle.verify(locked, self.output, self.notices)
        manifest_path = self.output / "FactoryFX/factoryfx-manifest.json"
        manifest = json.loads(manifest_path.read_text())
        self.assertEqual(manifest["distribution"], "production-four")
        self.assertEqual(len(manifest["plugins"]), 4)
        self.assertFalse(list(self.output.glob(".factoryfx-incoming-*")))
        # Fake production branding cannot turn a three-effect package into four.
        manifest["plugins"].pop()
        manifest_path.write_text(json.dumps(manifest))
        with self.assertRaises(ValueError):
            bundle.verify(locked, self.output, self.notices)
        self.assertEqual(bundle.distribution_for(releases[:3]), "production-three")
        # Scope reduction is explicit, never a four-to-three fallback.
        three = self.root / "three"
        three.mkdir()
        self.save_lock(*releases[:3])
        with patch.object(bundle, "download_release",
                          side_effect=lambda p, target: shutil.copyfile(archives[p["productId"]], target)):
            with patch.object(sys, "argv", ["bundle", "stage", "--require", "three", "--lock", str(self.lock), "--notices", str(self.notices), "--output", str(three)]):
                bundle.main()
        bundle.verify(releases[:3], three, self.notices)
        self.assertEqual(bundle.read_best_effort_report(releases[:3], three), releases[:3])
        self.assertEqual(json.loads((three / "FactoryFX/factoryfx-manifest.json").read_text())["distribution"], "production-three")
        self.assertFalse((three / "FactoryFX/ArSonKuPik").exists())
        self.assertFalse((three / "FactoryFX/licenses/arsonkupik-enhancer.txt").exists())

    def test_failed_second_artifact_never_publishes_partial_factory(self):
        p = dict(self.approved, productId="arson-verb",
                 sourceRepo="masarray/arsonverb",
                 assetName="ArSonVerb-Windows-x64-VST3.zip")
        (self.notices / "arson-verb.txt").write_text(
            "Reviewed Reverb fixture", encoding="utf-8")
        self.save_lock(self.approved, p)
        def fake_download(release, target):
            if release["productId"] != "arson-eq":
                raise ValueError("download failed")
            shutil.copyfile(self.archive, target)
        with patch.object(bundle, "download_release", side_effect=fake_download):
            with self.assertRaisesRegex(ValueError, "download failed"):
                bundle.stage(bundle.read_lock(self.lock), self.output, self.notices)
        self.assertFalse((self.output / "FactoryFX").exists())
        self.assertFalse(list(self.output.glob(".factoryfx-incoming-*")))


    def test_optional_bundle_skips_broken_plugin_and_keeps_verified_eq(self):
        other = dict(self.approved, productId="arson-verb",
                     sourceRepo="masarray/arsonverb",
                     assetName="ArSonVerb-Windows-x64-VST3.zip")
        (self.notices / "arson-verb.txt").write_text(
            "Reviewed optional Reverb", encoding="utf-8")
        self.save_lock(self.approved, other)

        def try_download(item, target):
            if item["productId"] == "arson-verb":
                raise ValueError("upstream artifact is not available")
            shutil.copyfile(self.archive, target)

        with patch.object(bundle, "download_release", side_effect=try_download):
            bundle.stage(bundle.read_lock(self.lock), self.output, self.notices,
                         best_effort=True)
        accepted = bundle.read_best_effort_report(bundle.read_lock(self.lock), self.output)
        self.assertEqual([p["productId"] for p in accepted], ["arson-eq"])
        bundle.verify(accepted, self.output, self.notices)
        manifest = json.loads(
            (self.output / "FactoryFX/factoryfx-manifest.json").read_text())
        self.assertEqual(manifest["distribution"], "engineering-partial")
        self.assertEqual(len(manifest["plugins"]), 1)
        self.assertFalse(list(self.output.glob(".factoryfx-incoming-*")))
        self.assertFalse((self.output / "FactoryFX/ArSonVerb").exists())

    def test_optional_bundle_all_unavailable_does_not_block_mixer(self):
        self.save_lock(self.approved)
        with patch.object(bundle, "download_release", side_effect=OSError("offline")):
            bundle.stage(bundle.read_lock(self.lock), self.output, self.notices,
                         best_effort=True)
        self.assertFalse((self.output / "FactoryFX").exists())
        accepted = bundle.read_best_effort_report(bundle.read_lock(self.lock), self.output)
        self.assertEqual(accepted, [])
        bundle.verify(accepted, self.output, self.notices)
        report = json.loads((self.output / "FACTORYFX_STAGE_REPORT.json").read_text())
        self.assertEqual(report["omitted"][0]["productId"], "arson-eq")
        report["included"] = [{"productId": "unapproved-module",
                               "artifactSha256": "a" * 64}]
        (self.output / "FACTORYFX_STAGE_REPORT.json").write_text(json.dumps(report))
        with self.assertRaises(ValueError):
            bundle.read_best_effort_report(bundle.read_lock(self.lock), self.output)

    def test_optional_bundle_empty_reviewed_lock_is_valid_core_only(self):
        self.save_lock()
        bundle.stage(bundle.read_lock(self.lock), self.output, self.notices,
                     best_effort=True)
        self.assertFalse((self.output / "FactoryFX").exists())
        self.assertEqual(
            bundle.read_best_effort_report(bundle.read_lock(self.lock), self.output),
            [])

    def test_production_names_are_exact_not_count_only(self):
        refs = [dict(self.approved, productId=pid) for pid in
                ("arson-eq", "arson-comp", "arson-harmony", "arson-color")]
        self.assertEqual(bundle.distribution_for(refs), "engineering-partial")


    def test_standard_best_effort_cannot_silently_ship_three(self):
        records = [dict(self.approved, productId=pid,
                        sourceRepo="masarray/askp-vst" if pid=="arsonkupik-enhancer" else bundle.OWNED[pid][0])
                   for pid in sorted(bundle.FOUR_IDS)]
        self.assertTrue(bundle.standard_ready(records))
        for p in records:
            (self.notices / (p["productId"] + ".txt")).write_text("fixture")
        with patch.object(bundle, "download_release", side_effect=OSError("supplier offline")):
            with self.assertRaises(OSError):
                bundle.stage(records, self.output, self.notices, best_effort=True)
        self.assertFalse((self.output / "FactoryFX").exists())
        self.assertFalse((self.output / "FACTORYFX_STAGE_REPORT.json").exists())

    def test_standard_report_rejects_omission_and_old_optional_label(self):
        records = [dict(self.approved, productId=pid) for pid in sorted(bundle.FOUR_IDS)]
        included = [{"productId": p["productId"], "artifactSha256": p["artifactSha256"]}
                    for p in records]
        report = dict(schemaVersion=1, mode="standard-four", included=included, omitted=[])
        target = self.output / "FACTORYFX_STAGE_REPORT.json"
        target.write_text(json.dumps(report))
        self.assertEqual(bundle.read_best_effort_report(records, self.output), records)
        report.update(included=included[:-1], omitted=[{"productId": records[-1]["productId"], "reason": "OSError"}])
        target.write_text(json.dumps(report))
        with self.assertRaises(ValueError):
            bundle.read_best_effort_report(records, self.output)
        report.update(mode="best-effort", included=included, omitted=[])
        target.write_text(json.dumps(report))
        with self.assertRaises(ValueError):
            bundle.read_best_effort_report(records, self.output)


    def test_three_scope_rejects_missing_extra_wrong_identity_and_supplier_failure(self):
        records = [dict(self.approved, productId=pid, sourceRepo=bundle.OWNED[pid][0])
                   for pid in sorted(bundle.THREE_IDS)]
        args = ["bundle", "preflight", "--lock", str(self.lock),
                "--notices", str(self.notices), "--require", "three"]
        for p in records:
            (self.notices / (p["productId"] + ".txt")).write_text("fixture")
        for invalid in (records[:2], records + [dict(self.approved, productId="arsonkupik-enhancer", sourceRepo="masarray/askp-vst")],
                        records[:2] + [dict(self.approved, productId="arson-color", sourceRepo="masarray/arson-color")]):
            self.save_lock(*invalid)
            with patch.object(sys, "argv", args), self.assertRaisesRegex(ValueError, "Three-FX"):
                bundle.main()
        self.save_lock(*records)
        with patch.object(sys, "argv", args):
            bundle.main()
        with patch.object(bundle, "download_release", side_effect=OSError("supplier offline")):
            with self.assertRaises(OSError):
                bundle.stage(records, self.output, self.notices, best_effort=True)
        self.assertFalse((self.output / "FactoryFX").exists())
        self.assertFalse((self.output / "FACTORYFX_STAGE_REPORT.json").exists())
        included = [{"productId": p["productId"], "artifactSha256": p["artifactSha256"]} for p in records]
        (self.output / "FACTORYFX_STAGE_REPORT.json").write_text(json.dumps(dict(schemaVersion=1, mode="standard-three", included=included[:-1], omitted=[{"productId": records[-1]["productId"], "reason": "OSError"}])))
        with self.assertRaises(ValueError):
            bundle.read_best_effort_report(records, self.output)

    def test_release_preflight_requires_exact_four_and_complete_notices(self):
        records = [dict(self.approved, productId=pid,
                        sourceRepo="masarray/askp-vst" if pid=="arsonkupik-enhancer" else bundle.OWNED[pid][0])
                   for pid in sorted(bundle.FOUR_IDS)]
        args = ["factoryfx_release_bundle.py", "preflight", "--lock", str(self.lock),
                "--notices", str(self.notices), "--require", "four"]
        self.save_lock(*records[:3])
        with patch.object(sys, "argv", args), self.assertRaisesRegex(ValueError, "Four-FX"):
            bundle.main()
        self.save_lock(*records)
        for p in records[:-1]:
            (self.notices / (p["productId"] + ".txt")).write_text("reviewed fixture")
        (self.notices / (records[-1]["productId"] + ".txt")).unlink(missing_ok=True)
        with patch.object(sys, "argv", args), self.assertRaisesRegex(ValueError, "notice missing"):
            bundle.main()
        (self.notices / (records[-1]["productId"] + ".txt")).write_text("reviewed fixture")
        with patch.object(sys, "argv", args), patch.object(bundle, "download_release") as download:
            bundle.main()
            download.assert_not_called()

class WatchTests(unittest.TestCase):
    def test_four_suppliers_are_monitored_and_missing_is_not_approved(self):
        def fake(repo):
            if repo == "masarray/vst-enhancer":
                return dict(tag_name="v0.5.26", published_at="2026-08-23T23:40:39Z",
                            prerelease=False,
                            assets=[{"name": "ArSonKuPik-v0.5.26-Windows-x64-VST3.zip"}])
            return None
        snapshot = watch.snapshot(fake)
        self.assertEqual([x["productId"] for x in snapshot["observed"]],
                         ["arson-eq", "arson-comp", "arson-verb", "arsonkupik-enhancer"])
        self.assertIsNone(snapshot["observed"][0]["releaseTag"])
        self.assertEqual(snapshot["observed"][3]["releaseTag"], "v0.5.26")
        self.assertNotIn("approved", json.dumps(snapshot))

    def test_standalone_stable_cannot_hide_newer_usable_integration_vst3(self):
        releases = [
            dict(tag_name="v0.2.0", published_at="2026-11-01T07:59:05Z",
                 draft=False, prerelease=False,
                 assets=[{"name": "ArSonComp-0.2.0-Windows-x64-Setup.exe"}]),
            dict(tag_name="v0.2.0-sc220-vst3-test",
                 published_at="2026-11-03T23:42:19Z", draft=False,
                 prerelease=True,
                 assets=[{"name": "ArSonComp-v0.2.0-Windows-x64-VST3.zip"}]),
        ]
        selected = watch.select_candidate(releases, "masarray/arson-comp")
        self.assertEqual(selected["tag_name"], "v0.2.0-sc220-vst3-test")
        snap = watch.snapshot(lambda repo: selected if repo == "masarray/arson-comp" else None)
        self.assertTrue(snap["observed"][1]["prerelease"])
        self.assertEqual(snap["observed"][1]["windowsVst3Asset"],
                         "ArSonComp-v0.2.0-Windows-x64-VST3.zip")

    def test_ambiguous_binaries_and_drafts_fail_closed(self):
        releases = [
            dict(tag_name="draft", published_at="2026-11-09", draft=True,
                 assets=[{"name": "ArSonComp-Windows-x64-VST3.zip"}]),
            dict(tag_name="bad", published_at="2026-11-08", draft=False, assets=[
                {"name": "one-Windows-x64-VST3.zip"},
                {"name": "two-Windows-x64-VST3.zip"}])]
        with self.assertRaisesRegex(ValueError, "ambiguous"):
            watch.select_candidate(releases, "masarray/arson-comp")
        self.assertIsNone(watch.select_candidate(releases[:1], "masarray/arson-comp"))


if __name__ == "__main__":
    unittest.main()
