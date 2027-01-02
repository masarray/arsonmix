"""Verify immutable Beta.20 candidate evidence before any publication action."""
import hashlib
import json
import sys
from xml.etree import ElementTree
from pathlib import Path
from zipfile import ZipFile

PIN = {
    "source": "e097954190fc27fc5e437200efc12c635c8e9d0a",
    "archive": "baa6b4a474f43c557be068ead7aa6df7b81495508646caa2c9925128745849b1",
    "setup": "9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0",
    "app": "0701d96a2fc3d4aed6889af600927ccb0f56c532681a8bc81f93ef723aa960f7",
    "cef": "9608bfe1474d9540f2081e3eea752588d7bea33734337fd1d1253acd6bae18d2",
    "installerReceipt": "03dcda3a1f5a7a6660fafa91d2b671411e4741262f1c30438dae06a5da8bb8b4",
    "migrationReceipt": "9ee46cfff86184dd313ec006138626b2d126d9768975d3050382309504dab5b8",
    "baseline": "db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc"
}
SETUP = "ArSonMix-NativeSVG-Windows-x64-Setup-Preview.exe"
MANIFEST = "INSTALLER_PROVENANCE.json"
GUI = "native-startup/native-startup.json"
MIGRATION = "native-migration/NATIVE_INSTALLER_MIGRATION.json"


def sha(stream):
    return hashlib.file_digest(stream, "sha256").hexdigest()


def require_equal(data, expected, label):
    if not isinstance(data, dict):
        raise ValueError(f"{label} is not an object")
    for key, value in expected.items():
        if type(data.get(key)) is not type(value) or data[key] != value:
            raise ValueError(f"{label} mismatch: {key}")


def json_object(z, name):
    if z.getinfo(name).file_size > 128 * 1024:
        raise ValueError(f"Oversized receipt: {name}")
    def unique_pairs(pairs):
        obj = dict(pairs)
        if len(obj) != len(pairs):
            raise ValueError(f"Duplicate JSON key: {name}")
        return obj
    return json.loads(z.read(name).decode("utf-8-sig"), object_pairs_hook=unique_pairs)


def verify(archive, pin=PIN):
    with open(archive, "rb") as f:
        if sha(f) != pin["archive"]:
            raise ValueError("GitHub Actions archive SHA-256 mismatch")
        f.seek(0)
        with ZipFile(f) as z:
            if sorted(z.namelist()) != sorted([SETUP, MANIFEST, GUI, MIGRATION]):
                raise ValueError("Unexpected, duplicate or unsafe archive members")
            with z.open(SETUP) as exe:
                if sha(exe) != pin["setup"]:
                    raise ValueError("Installer SHA-256 mismatch")
            for name, field in ((MANIFEST, "installerReceipt"), (MIGRATION, "migrationReceipt")):
                with z.open(name) as receipt:
                    if sha(receipt) != pin[field]:
                        raise ValueError(f"Receipt differs from protected scan: {name}")
            require_equal(json_object(z, MANIFEST), {
                "sourceCommit": pin["source"], "appVersion": "0.5.0-beta.20",
                "installerSha256": pin["setup"], "guiSha256": pin["app"],
                "browserRuntimeManifestSha256": pin["cef"],
                "browserRuntimeInstall": "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE",
                "factoryFxInstall": "VERIFIED_LOCK_AND_RESOURCE_HASHES_FRESH_AND_UPGRADE",
                "factoryFxInstalledScanCount": 2,
                "mode": "PER_USER_NO_AUTOARM",
                "certification": "NATIVE_SVG_PRIVATE_PREVIEW__NOT_PUBLIC_FAT",
            }, "Installer receipt")
            require_equal(json_object(z, GUI), {
                "sourceCommit": pin["source"], "exeSha256": pin["app"],
                "renderer": "NATIVE_JUCE_PRIMARY", "nativeMultibandPickerVerified": True,
                "nativeOwnedPlayerOpenCloseReopen": True, "alosisEditorRasterVerified": True,
                "audioDeviceOpened": False, "nativeShowing": True, "legacyShowing": False,
            }, "Installed GUI receipt")
            require_equal(json_object(z, MIGRATION), {
                "schema": "arsonmix.native-installer-migration.v1",
                "baselineTag": "v0.5.0-beta.19",
                "baselineSourceCommit": "f84d8953051905c51b3686507a317512fe02f84f",
                "baselineInstallerSha256": pin["baseline"], "candidateSourceCommit": pin["source"],
                "candidateInstallerSha256": pin["setup"], "installedNativeGui": "READY_NO_AUDIO",
                "preservedUserFiles": True, "manualRollback": True,
                "manualRollbackMethod": "UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA19",
                "automaticRollback": "NOT_TESTED", "hardwareFat": "PENDING", "publicRelease": False,
            }, "Migration receipt")
    return {"source": pin["source"], "installerSha256": pin["setup"],
            "softwareMigration": "VERIFIED", "hardwareFat": "PENDING",
            "publication": "NOT_PERFORMED"}


FX_PIN = "65be5dd2268f392b338d1a1d11329838d01bafc7b5dd45d64655a0e70317908d"
FX_TESTS = {
    "NativeGraphLatencyAlignedFanInAndHardwarePCM",
    "NativePluginCatalogScanFolderPersistence",
    "P0DynamicMixerSessionDocumentAndCrashSafeRecovery",
    "P0LivePortableMixerSaveOverwriteAndRecovery",
    "WavesVst3IdentityAndStartupCrashRecovery",
    "Vst3WaveShellHostContextOrderingFixture",
    "ProductVst3RuntimeProcessStateHangCrash",
    "SessionFxCaptureTransaction", "BrowserPcmContinuity", "BrowserPcmRcDriftJitterLongSoak",
    "IndependentClockASRCDriftJitterSoak", "NonDestructiveAudioSetupRetainsMixerDocument", "NativeDeviceApplyPinValidationAndRollbackEvidence",
}


def verify_fx(archive, pin=FX_PIN, source=PIN["source"]):
    with open(archive, "rb") as f:
        if sha(f) != pin:
            raise ValueError("FX evidence archive digest mismatch")
        f.seek(0)
        with ZipFile(f) as z:
            if sorted(z.namelist()) != sorted(["receipt.json", "selected-tests.json",
                                              "results.xml", "LastTest.log",
                                              "dist-before.json", "dist-after.json", "application-process-results.xml", "ApplicationProcessLastTest.log"]):
                raise ValueError("Unexpected FX evidence members")
            for name in z.namelist():
                if z.getinfo(name).file_size > 4 * 1024 * 1024:
                    raise ValueError("Oversized FX evidence: " + name)
            receipt = json_object(z, "receipt.json")
            require_equal(receipt, {"sourceCommit": source, "exeSha256": PIN["app"], "pass": True,
                                    "scope": "TARGETED_THIRTEEN_P0_CTESTS_NOT_FULL_CTEST", "applicationInput": "NOT_RUN_NO_SUPPORTED_HOST_ENDPOINT"}, "FX receipt")
            before, after = z.read("dist-before.json"), z.read("dist-after.json")
            if before != after or hashlib.sha256(before).hexdigest() != receipt.get("distInventorySha256"):
                raise ValueError("FX CTest changed staged package inventory")
            inventory = json.loads(before.decode("utf-8-sig"))
            if not isinstance(inventory, list) or not inventory or any(not isinstance(x, dict) for x in inventory):
                raise ValueError("Malformed package inventory")
            names_in_dist = [x.get("path") for x in inventory]
            if len(set(names_in_dist)) != len(names_in_dist):
                raise ValueError("Duplicate package paths")
            exe = [x for x in inventory if x.get("path") == "ArSonMix-GUI10CH-P012-Windows-x64.exe"]
            if len(exe) != 1 or exe[0].get("kind") != "file" or exe[0].get("sha256") != PIN["app"]:
                raise ValueError("FX CTest package executable differs from release")
            names = receipt.get("tests")
            if not isinstance(names, list) or len(names) != len(FX_TESTS) or set(names) != FX_TESTS:
                raise ValueError("FX receipt test names mismatch")
            selected = json_object(z, "selected-tests.json")
            listed = [t.get("name") for t in selected.get("tests", [])]
            if len(listed) != len(FX_TESTS) or set(listed) != FX_TESTS:
                raise ValueError("FX selected test names mismatch")
            xml = ElementTree.fromstring(z.read("results.xml"))
            cases = list(xml.iter("testcase"))
            if len(cases) != len(FX_TESTS) or {t.get("name") for t in cases} != FX_TESTS:
                raise ValueError("FX JUnit case names mismatch")
            if any(t.find(bad) is not None for t in cases for bad in ("failure", "error", "skipped")):
                raise ValueError("FX JUnit reports non-passing case")
            appcases = list(ElementTree.fromstring(z.read("application-process-results.xml")).iter("testcase"))
            if len(appcases) != 1 or appcases[0].get("name") != "ApplicationInputProcessIsolation" or appcases[0].find("skipped") is None or any(appcases[0].find(bad) is not None for bad in ("failure", "error")):
                raise ValueError("Application input skip status differs from observed receipt")
            log = z.read("ApplicationProcessLastTest.log").decode("utf-8", errors="replace")
            if "No Windows playback endpoint; process-isolation replay not run." not in log and "This test requires Windows build 20348+ and WASAPI process loopback." not in log:
                raise ValueError("Application input skip not supported by endpoint evidence")
    return {"sourceCommit": source, "scope": "TARGETED_THIRTEEN_P0_CTESTS_NOT_FULL_CTEST", "pass": True}


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(f"Usage: {Path(sys.argv[0]).name} RC.zip FX.zip")
    try:
        print(json.dumps(verify(sys.argv[1])))
        print(json.dumps(verify_fx(sys.argv[2])))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Rejected: {exc}") from exc
