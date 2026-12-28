"""Verify immutable Beta.18 candidate evidence before any publication action."""
import hashlib
import json
import sys
from xml.etree import ElementTree
from pathlib import Path
from zipfile import ZipFile

PIN = {
    "source": "e69d917573330e4532c0375e8d79beec0e539538",
    "archive": "c8db43b234476b6fecc316ae7369e39a6904301fde591ca9d12b435963220834",
    "setup": "f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f",
    "app": "a842e5cf254ccdea596f87b29538de6f6cbf4115b3442c91c3348d687cd2677d",
    "cef": "42e73a282dd758f4d79f273c5048ea37a0151a2db389606be5f66804a91eb6f6",
    "installerReceipt": "6d543c91881b8d287d38029264eedccad39b3929c1abca2299606b2b786a899b",
    "migrationReceipt": "aa14319c2ea87dc92f8e7a7d56118a04894fa195763d0b18dabbba5e3394ab4c",
    "baseline": "1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5"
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
                "sourceCommit": pin["source"], "appVersion": "0.5.0-beta.18",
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
                "baselineTag": "v0.5.0-beta.16",
                "baselineSourceCommit": "9f619e1419e548d98a4c67534086774663fbe596",
                "baselineInstallerSha256": pin["baseline"], "candidateSourceCommit": pin["source"],
                "candidateInstallerSha256": pin["setup"], "installedNativeGui": "READY_NO_AUDIO",
                "preservedUserFiles": True, "manualRollback": True,
                "manualRollbackMethod": "UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA16",
                "automaticRollback": "NOT_TESTED", "hardwareFat": "PENDING", "publicRelease": False,
            }, "Migration receipt")
    return {"source": pin["source"], "installerSha256": pin["setup"],
            "softwareMigration": "VERIFIED", "hardwareFat": "PENDING",
            "publication": "NOT_PERFORMED"}


FX_PIN = "1a254c7199a6888886cea02a2932c1e8d652d7f625be2728bd5c5d38e67fdc93"
FX_TESTS = {
    "NativePluginCatalogScanFolderPersistence",
    "P0DynamicMixerSessionDocumentAndCrashSafeRecovery",
    "P0LivePortableMixerSaveOverwriteAndRecovery",
    "WavesVst3IdentityAndStartupCrashRecovery",
    "Vst3WaveShellHostContextOrderingFixture",
    "ProductVst3RuntimeProcessStateHangCrash",
}


def verify_fx(archive, pin=FX_PIN, source=PIN["source"]):
    with open(archive, "rb") as f:
        if sha(f) != pin:
            raise ValueError("FX evidence archive digest mismatch")
        f.seek(0)
        with ZipFile(f) as z:
            if sorted(z.namelist()) != sorted(["receipt.json", "selected-tests.json",
                                              "results.xml", "LastTest.log",
                                              "dist-before.json", "dist-after.json"]):
                raise ValueError("Unexpected FX evidence members")
            for name in z.namelist():
                if z.getinfo(name).file_size > 4 * 1024 * 1024:
                    raise ValueError("Oversized FX evidence: " + name)
            receipt = json_object(z, "receipt.json")
            require_equal(receipt, {"sourceCommit": source, "exeSha256": PIN["app"], "pass": True,
                                    "scope": "TARGETED_SIX_FX_CTESTS_NOT_FULL_CTEST"}, "FX receipt")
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
    return {"sourceCommit": source, "scope": "TARGETED_SIX_FX_CTESTS_NOT_FULL_CTEST", "pass": True}


if __name__ == "__main__":
    if len(sys.argv) != 3:
        raise SystemExit(f"Usage: {Path(sys.argv[0]).name} RC.zip FX.zip")
    try:
        print(json.dumps(verify(sys.argv[1])))
        print(json.dumps(verify_fx(sys.argv[2])))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Rejected: {exc}") from exc
