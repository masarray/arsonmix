import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
import zipfile

SPEC = importlib.util.spec_from_file_location("trust", Path(__file__).resolve().parents[1] / "scripts/release_trust_manifest.py")
trust = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(trust)
TAG = "v0.5.0-alpha.99"
SHA = "a" * 40

class TrustTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def write(self, name, data):
        (self.root / name).write_text(json.dumps(data), encoding="utf-8")

    def fixture(self, platform, tag=TAG):
        binaries, meta, sums = trust.layout(platform, tag)
        if platform == "windows":
            (self.root / binaries[0]).write_bytes(b"synthetic installer")
            with zipfile.ZipFile(self.root / binaries[1], "w") as z:
                z.write(self.root / binaries[0], binaries[0])
            gui = b"synthetic gui"
            if tag in trust.WINDOWS_BETAS:
                self.write(trust.M9_SOURCE, trust.m9_source_inventory(SHA, tag))
            h = hashlib.sha256(gui).hexdigest()
            build = {"sourceCommit": SHA, "exeSha256": h, "executable": "ArSonMix.exe"}
            if tag in (trust.WEBVIEW_BETA, trust.BROWSER_BETA):
                evidence = {"mixerPresentation": "WEBVIEW_DESKTOP_PROFILE",
                            "exeSha256": h, "launchVerified": True, "nativeFx": list(
                                trust.BROWSER_WEBVIEW_FX if tag == trust.BROWSER_BETA else trust.WEBVIEW_FX)}
                build.update(mixerPresentation="WEBVIEW_DESKTOP_PRIMARY",
                             webViewStartupSmoke="EXACT_PACKAGED_EXE_GUI_READY_NO_AUDIO",
                             fatStatus="SOFTWARE_VERIFIED_PREVIEW_CANDIDATE",
                             ownerAcceptedRuntimeBaseline=trust.WEBVIEW_PHYSICAL_BASELINE,
                             nativeFxInventory=evidence)
            component = None
            loader_meta = {}
            if tag == trust.BROWSER_BETA:
                payload = b"fixture CEF"
                info = json.dumps({"sourceCommit": SHA, "sdkSha256": trust.BROWSER_SDK,
                                   "files": {"libcef.dll": hashlib.sha256(payload).hexdigest()}})
                manifest_hash = hashlib.sha256(info.encode()).hexdigest()
                with zipfile.ZipFile(self.root / binaries[3], "w") as z:
                    z.writestr("BrowserRuntime/libcef.dll", payload)
                    z.writestr("BrowserRuntime/CEF_RUNTIME_PROVENANCE.json", info)
                build.update(browserRuntimeDelivery="EXTERNAL_COMPONENT_REQUIRED",
                             browserRuntime={"sourceCommit": SHA, "sdkSha256": trust.BROWSER_SDK,
                                             "manifestSha256": manifest_hash})
                component = {"schema": "arsonmix.windows-browser-split.v1", "sourceCommit": SHA,
                             "name": binaries[3], "bytes": (self.root / binaries[3]).stat().st_size,
                             "sha256": trust.file_hash(self.root / binaries[3]), "sdkSha256": trust.BROWSER_SDK,
                             "runtimeManifestSha256": manifest_hash}
                loader_meta = {"browserRuntimeInstall": "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE",
                               "browserRuntimeManifestSha256": manifest_hash}
            with zipfile.ZipFile(self.root / binaries[2], "w") as z:
                z.writestr("ArSonMix.exe", gui)
                if component:
                    z.writestr("BROWSER_COMPONENT.json", json.dumps(component))
                    z.writestr("BUILD_PROVENANCE.json", json.dumps(build))
                if tag in (trust.WEBVIEW_BETA, trust.BROWSER_BETA):
                    z.writestr(trust.WEBVIEW_INVENTORY, json.dumps(evidence))
                if tag in trust.WINDOWS_BETAS:
                    z.write(self.root / trust.M9_SOURCE, trust.M9_SOURCE)
            self.write(meta[0], build)
            self.write(meta[1], {"sourceCommit": SHA, "guiSha256": h, "appVersion": tag[1:],
                                 "installerSha256": trust.file_hash(self.root / binaries[0]), **loader_meta})
            self.write(meta[2], {"test": True})
        else:
            (self.root / binaries[0]).write_bytes(b"synthetic package")
            self.write(meta[0], {"sourceCommit": SHA, "tag": TAG, "platform": platform, "asset": binaries[0],
                                 "assetSha256": trust.file_hash(self.root / binaries[0])})
        (self.root / sums).write_text("".join(f"{trust.file_hash(self.root / n)}  {n}\n" for n in binaries))
        return binaries, meta, sums

    def test_browser_setup_beta_only_admits_the_verified_setup(self):
        tag = trust.AUDIO_IO_BETA
        binaries, metadata, checksums = trust.layout("windows", tag)
        self.assertEqual(binaries, [f"ArSonMix-{tag}-Windows-x64-Setup.exe"])
        setup = self.root / binaries[0]
        setup.write_bytes(b"synthetic verified Setup")
        sha = trust.file_hash(setup)
        (self.root / checksums).write_text(f"{sha}  {setup.name}\n")
        self.write(trust.M9_SOURCE, trust.m9_source_inventory(SHA, tag))
        self.write(metadata[0], {
            "sourceCommit": SHA, "exeSha256": "b" * 64,
            "mixerPresentation": "WEBVIEW_DESKTOP_PRIMARY",
            "webViewStartupSmoke": "EXACT_PACKAGED_EXE_GUI_READY_NO_AUDIO",
            "fatStatus": "SOFTWARE_VERIFIED_PREVIEW_CANDIDATE",
            "nativeFxInventory": {"mixerPresentation": "WEBVIEW_DESKTOP_PROFILE",
                                  "exeSha256": "b" * 64, "launchVerified": True,
                                  "nativeFx": [*trust.BROWSER_WEBVIEW_FX, "ArSon Bender FLUX"]},
            "browserRuntimeDelivery": "VERIFIED",
            "browserRuntime": {"sourceCommit": SHA, "sdkSha256": trust.BROWSER_SDK,
                               "manifestSha256": "c" * 64},
        })
        installer = {"sourceCommit": SHA, "installerSha256": sha,
                     "appVersion": tag[1:], "guiSha256": "b" * 64,
                     "updaterTest": "WM_CLOSE_IN_PLACE_SHA256_AND_USER_DATA_PRESERVED",
                     "vbCablePayload": "OFFICIAL_STANDARD_ARCHIVE_VERIFIED_FRESH_AND_UPGRADE_NO_DRIVER_EXECUTION_IN_SILENT_TEST",
                     "browserRuntimeInstall": "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE",
                     "browserRuntimeManifestSha256": "c" * 64}
        self.write(metadata[1], installer)
        self.write(metadata[2], {"test": True})
        receipt = trust.calculate(self.root, "windows", tag, SHA)
        self.assertEqual(receipt["portableFileInventory"], [])
        self.assertEqual(len(receipt["assets"]), 6)
        self.write("RELEASE_TRUST-windows.json", receipt)
        self.assertEqual(trust.calculate(self.root, "windows", tag, SHA, True), receipt)
        valid_build = trust.json_file(self.root / metadata[0])
        outdated_build = dict(valid_build, nativeFxInventory=dict(valid_build["nativeFxInventory"],
                              nativeFx=list(trust.BROWSER_WEBVIEW_FX)))
        self.write(metadata[0], outdated_build)
        with self.assertRaisesRegex(ValueError, "Browser Setup provenance"):
            trust.calculate(self.root, "windows", tag, SHA, True)
        self.write(metadata[0], valid_build)
        self.write(metadata[1], dict(installer, browserRuntimeManifestSha256="d" * 64))
        with self.assertRaisesRegex(ValueError, "Browser Setup provenance"):
            trust.calculate(self.root, "windows", tag, SHA, True)

    def test_windows_manifest_and_transferred_bytes(self):
        self.fixture("windows")
        m = trust.calculate(self.root, "windows", TAG, SHA)
        self.assertEqual(len(m["assets"]), 7)
        self.assertEqual(m["portableFileInventory"][0]["path"], "ArSonMix.exe")
        self.write("RELEASE_TRUST-windows.json", m)
        self.assertEqual(trust.calculate(self.root, "windows", TAG, SHA, True), m)

    def test_browser_beta_split_assets_and_descriptor_are_bound(self):
        tag = trust.BROWSER_BETA
        binaries, meta, sums = self.fixture("windows", tag)
        self.assertEqual(len(trust.calculate(self.root, "windows", tag, SHA)["assets"]), 9)
        evidence = trust.json_file(self.root / meta[1])
        evidence["browserRuntimeManifestSha256"] = "b" * 64
        self.write(meta[1], evidence)
        with self.assertRaisesRegex(ValueError, "Browser delivery differs"):
            trust.calculate(self.root, "windows", tag, SHA)

    def test_browser_beta_rejects_installer_without_bundled_runtime(self):
        tag = trust.BROWSER_BETA
        _, meta, _ = self.fixture("windows", tag)
        evidence = trust.json_file(self.root / meta[1])
        evidence["browserRuntimeInstall"] = "EXTERNAL_COMPONENT_REQUIRED"
        self.write(meta[1], evidence)
        with self.assertRaisesRegex(ValueError, "Browser delivery differs"):
            trust.calculate(self.root, "windows", tag, SHA)

    def test_linux_and_macos(self):
        for platform in ("linux", "macos"):
            with self.subTest(platform=platform):
                self.fixture(platform)
                self.assertEqual(len(trust.calculate(self.root, platform, TAG, SHA)["assets"]), 3)
                for f in self.root.iterdir():
                    f.unlink()

    def test_beta14_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.14"
        sha = "143f15feff70b3a5f2502fc5002f3ea939635e61"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+g143f15fe", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.14"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()

    def test_beta16_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.16"
        sha = "9f619e1419e548d98a4c67534086774663fbe596"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+g9f619e14", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.16"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()

    def test_beta17_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.17"
        sha = "4105366b03eb4f3070d473c81cc837e4d79c35d4"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+g4105366b", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.17"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()

    def test_beta18_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.18"
        sha = "e69d917573330e4532c0375e8d79beec0e539538"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+ge69d9175", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.18"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()

    def test_beta19_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.19"
        sha = "f84d8953051905c51b3686507a317512fe02f84f"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+gf84d8953", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.19"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()


    def test_beta20_native_preview_requires_exact_product_and_honest_profile(self):
        tag = "v0.5.0-beta.20"
        sha = "e097954190fc27fc5e437200efc12c635c8e9d0a"
        for platform in ("linux", "macos"):
            binaries, meta, sums = self.fixture(platform, tag)
            data = trust.json_file(self.root / meta[0])
            data.update(sourceCommit=sha, tag=tag, qualificationOnly=False,
                        releaseProfile="native-platform-preview",
                        applicationVersion="0.5.0-dev+ge0979541", browserWorkspace=False)
            if platform == "macos":
                data["minimumMacOSDeploymentTarget"] = "13.3"
                self.write(meta[0], {**data, "minimumMacOSDeploymentTarget": "12.0"})
                with self.assertRaisesRegex(ValueError, "macOS deployment target mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            self.write(meta[0], data)
            self.assertEqual(trust.calculate(self.root, platform, tag, sha)["sourceCommit"], sha)
            with self.assertRaisesRegex(ValueError, "Invalid release identity"):
                trust.calculate(self.root, platform, tag, SHA)
            for key, value in (("qualificationOnly", True), ("applicationVersion", "0.5.0-beta.20"),
                               ("browserWorkspace", True)):
                self.write(meta[0], {**data, key:value})
                with self.assertRaisesRegex(ValueError, "Native preview identity/profile mismatch"):
                    trust.calculate(self.root, platform, tag, sha)
            for path in self.root.iterdir():
                path.unlink()



    def test_tampered_bytes(self):
        binaries, _, _ = self.fixture("windows")
        (self.root / binaries[0]).write_bytes(b"altered")
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            trust.calculate(self.root, "windows", TAG, SHA)

    def test_wrong_source(self):
        self.fixture("linux")
        with self.assertRaisesRegex(ValueError, "provenance mismatch"):
            trust.calculate(self.root, "linux", TAG, "b"*40)

    def test_extra_file_and_invalid_tag(self):
        self.fixture("linux")
        (self.root / "unknown.txt").write_text("extra")
        with self.assertRaisesRegex(ValueError, "Unexpected"):
            trust.calculate(self.root, "linux", TAG, SHA)
        with self.assertRaisesRegex(ValueError, "Invalid"):
            trust.calculate(self.root, "linux", "../tag", SHA)

    def test_duplicate_checksum(self):
        _, _, sums = self.fixture("macos")
        p = self.root / sums
        p.write_text(p.read_text()*2)
        with self.assertRaisesRegex(ValueError, "duplicate"):
            trust.calculate(self.root, "macos", TAG, SHA)

    def test_zip_traversal_and_duplicate(self):
        for names in [("../escape",), ("App.exe", "app.exe")]:
            path = self.root / "bad.zip"
            with zipfile.ZipFile(path, "w") as z:
                for n in names:
                    z.writestr(n, b"test")
            with self.assertRaises(ValueError):
                trust.zip_inventory(path)

    def test_windows_aliases_and_file_directory_collisions(self):
        for names in [("CON.txt",), ("file. ",), ("dir/LPT1.bin",),
                      ("App", "app/child"), ("x?y",), ("x\u0001y",)]:
            with self.subTest(names=names):
                path = self.root / "bad.zip"
                with zipfile.ZipFile(path, "w") as z:
                    for name in names:
                        z.writestr(name, b"test")
                with self.assertRaises(ValueError):
                    trust.zip_inventory(path)

    def test_duplicate_metadata_keys(self):
        self.fixture("linux")
        path = self.root / "LINUX_PROVENANCE.json"
        path.write_text('{"sourceCommit":"a","sourceCommit":"b"}')
        with self.assertRaisesRegex(ValueError, "Duplicate JSON"):
            trust.calculate(self.root, "linux", TAG, SHA)

    def test_draft_uploaded_asset_identity(self):
        self.fixture("windows")
        m = trust.calculate(self.root, "windows", TAG, SHA)
        self.write("RELEASE_TRUST-windows.json", m)
        release = {"tag_name": TAG, "target_commitish": SHA, "draft": True,
                   "assets": [{"name": p.name, "size": p.stat().st_size, "state": "uploaded",
                               "digest": "sha256:" + trust.file_hash(p)} for p in self.root.iterdir()]}
        trust.verify_uploaded_draft(self.root, release, TAG, SHA)
        release["assets"][0]["digest"] = "sha256:" + "0"*64
        with self.assertRaisesRegex(ValueError, "digest mismatch"):
            trust.verify_uploaded_draft(self.root, release, TAG, SHA)

    def test_exact_windows_beta_keeps_same_byte_and_source_checks(self):
        tag = "v0.5.0-beta.1"
        binaries, _, _ = self.fixture("windows", tag)
        m = trust.calculate(self.root, "windows", tag, SHA)
        self.assertEqual(m["tag"], tag)
        self.write("RELEASE_TRUST-windows.json", m)
        self.assertEqual(trust.calculate(self.root, "windows", tag, SHA, True), m)
        release = {"tag_name": tag, "target_commitish": SHA, "draft": True,
                   "prerelease": True,
                   "assets": [{"name": p.name, "size": p.stat().st_size, "state": "uploaded",
                               "digest": "sha256:" + trust.file_hash(p)} for p in self.root.iterdir()]}
        trust.verify_uploaded_draft(self.root, release, tag, SHA)
        for invalid in (False, "true", None):
            release["prerelease"] = invalid
            with self.subTest(prerelease=invalid), self.assertRaisesRegex(ValueError, "Draft release identity"):
                trust.verify_uploaded_draft(self.root, release, tag, SHA)
        with self.assertRaisesRegex(ValueError, "Windows source provenance"):
            trust.calculate(self.root, "windows", tag, "b" * 40, True)
        (self.root / binaries[0]).write_bytes(b"modified")
        with self.assertRaisesRegex(ValueError, "checksum mismatch"):
            trust.calculate(self.root, "windows", tag, SHA, True)

    def test_m9_public_beta_never_attests_an_rc_installer(self):
        self.fixture("windows", trust.M9_BETA)
        receipt = self.root / "INSTALLER_PROVENANCE.json"
        changed = json.loads(receipt.read_text())
        changed["appVersion"] = "0.5.0-beta.0"
        self.write(receipt.name, changed)
        with self.assertRaisesRegex(ValueError, "installer version"):
            trust.calculate(self.root, "windows", trust.M9_BETA, SHA)

    def test_m9_source_cannot_be_missing_or_point_to_floating_revisions(self):
        tag = trust.M9_BETA
        self.fixture("windows", tag)
        ref = self.root / trust.M9_SOURCE
        orig = ref.read_bytes()
        ref.unlink()
        with self.assertRaisesRegex(ValueError, "Unexpected, missing"):
            trust.calculate(self.root, "windows", tag, SHA)
        altered = json.loads(orig)
        altered["components"][1]["source"] = "https://github.com/masarray/antivals/archive/main.tar.gz"
        self.write(trust.M9_SOURCE, altered)
        with self.assertRaisesRegex(ValueError, "corresponding source does not match"):
            trust.calculate(self.root, "windows", tag, SHA)
        # Semantically correct JSON bytes must also match the packaged copy.
        ref.write_bytes(orig + b"\n")
        with self.assertRaisesRegex(ValueError, "different inside Portable"):
            trust.calculate(self.root, "windows", tag, SHA)

    def test_m9_main_dependencies_match_exercised_windows_preflight(self):
        repo = Path(__file__).resolve().parents[1]
        workflow = (repo / ".github/workflows/m9-integrated-release-readiness.yml").read_text()
        preflight = workflow.split("  beta-windows-preflight:", 1)[1]
        for _, repository, commit in trust.M9_EXTERNAL[:2]:
            self.assertIn(f"repository: {repository}\n          ref: {commit}", preflight)

    def test_m9_historical_source_and_current_factory_lock_preserve_exact_pins(self):
        lock = Path(__file__).resolve().parents[1] / "config/factoryfx-approved-releases.json"
        current = json.loads(lock.read_text())["plugins"]
        self.assertEqual({p["productId"] for p in current}, {"arson-comp", "arson-verb"})
        observed = {(p["sourceRepo"], p["sourceCommit"]) for p in current}
        historical = {(repo, commit) for _, repo, commit in trust.M9_EXTERNAL[2:]}
        # Public M9 was shipped with ArSonEQ; its corresponding-source
        # receipt is immutable. The 22 Dec owner decision affects new packages.
        retired = ("masarray/arson-eq", "1f9513d75faea306e06bafd7b68119d4b8bef276")
        self.assertIn(retired, historical)
        self.assertNotIn(retired, observed)
        self.assertEqual(observed, historical - {retired})

    def test_unapproved_beta_tags_and_other_platforms_remain_invalid(self):
        for platform, tag in (("linux", "v0.5.0-beta.1"),
                              ("macos", "v0.5.0-beta.1"),
                              ("linux", "v0.5.0-beta.2"),
                              ("macos", "v0.5.0-beta.2"),
                              ("linux", "v0.5.0-beta.3"),
                              ("linux", "v0.5.0-beta.4"),
                              ("windows", "v0.5.0-beta.7"),
                              ("linux", "v0.5.0-beta.6"),
                              ("macos", "v0.5.0-beta.6"),
                              ("windows", "v0.5.0-beta.01"),
                              ("windows", "v0.6.0-beta.1"),
                              ("windows", "v0.5.0-rc.1"),
                              ("windows", "v0.5.0")):
            with self.subTest(platform=platform, tag=tag), self.assertRaisesRegex(ValueError, "Invalid release"):
                trust.calculate(self.root, platform, tag, SHA)

    def test_public_webview_requires_full_fx_and_verified_windows_startup(self):
        tag = trust.WEBVIEW_BETA
        _, meta, _ = self.fixture("windows", tag)
        self.assertEqual(trust.calculate(self.root, "windows", tag, SHA)["tag"], tag)
        proof = json.loads((self.root / meta[0]).read_text())
        for k, value in (("mixerPresentation", "NATIVE_SVG_PRIMARY"),
                         ("webViewStartupSmoke", None),
                         ("fatStatus", "FIELD_PREVIEW_FULL_CTEST_NOT_RUN"),
                         ("ownerAcceptedRuntimeBaseline", "b" * 40),
                         ("nativeFxInventory", {"nativeFx": ["Enhancer"]})):
            with self.subTest(field=k):
                self.write(meta[0], dict(proof, **{k: value}))
                with self.assertRaisesRegex(ValueError, "full-FX evidence"):
                    trust.calculate(self.root, "windows", tag, SHA)

    def test_manifest_changes_when_metadata_changes(self):
        _, meta, _ = self.fixture("linux")
        old = trust.calculate(self.root, "linux", TAG, SHA)
        self.write("RELEASE_TRUST-linux.json", old)
        p = self.root / meta[0]
        d = json.loads(p.read_text()); d["new"] = "altered"; self.write(meta[0], d)
        self.assertNotEqual(trust.calculate(self.root, "linux", TAG, SHA, True), old)

if __name__ == "__main__":
    unittest.main()
