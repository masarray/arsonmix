"""Verify immutable Beta.10 candidate evidence before any publication action."""
import hashlib
import json
import sys
from pathlib import Path
from zipfile import ZipFile

PIN = {
    "source": "a09af5e4a34ecaecb6b2c5d4e83d942b65e48799",
    "archive": "dc7c81be5a97f737f6247d995ef9fb7ca64f14e379df771b13d1cebf86df86e1",
    "setup": "3db147883a0fdfb53720fe4a73ded6af84d93cd5d229016ba10957c00a5f36b6",
    "app": "dc23e6fb7cd1b8ce0f2c8185ae83050b0b825f8b5ee72a16e26a957526909b2f",
    "cef": "e236f2fa95b38229f46725004de1fd859cb0ce4b6be0bcf095c71c97b62e6d67",
    "baseline": "724fd87562e18827b6bab02b7bfe50b7d4dd3f0ed4da47cb0e24c5951f6a977e"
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
            require_equal(json_object(z, MANIFEST), {
                "sourceCommit": pin["source"], "appVersion": "0.5.0-beta.10",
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
                "baselineTag": "v0.5.0-beta.9",
                "baselineSourceCommit": "75619118d4d474f488513c0a32f212b9661bf278",
                "baselineInstallerSha256": pin["baseline"], "candidateSourceCommit": pin["source"],
                "candidateInstallerSha256": pin["setup"], "installedNativeGui": "READY_NO_AUDIO",
                "preservedUserFiles": True, "manualRollback": True,
                "manualRollbackMethod": "UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA9",
                "automaticRollback": "NOT_TESTED", "hardwareFat": "PENDING", "publicRelease": False,
            }, "Migration receipt")
    return {"source": pin["source"], "installerSha256": pin["setup"],
            "softwareMigration": "VERIFIED", "hardwareFat": "PENDING",
            "publication": "NOT_PERFORMED"}


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(f"Usage: {Path(sys.argv[0]).name} RC.zip")
    try:
        print(json.dumps(verify(sys.argv[1])))
    except (OSError, ValueError) as exc:
        raise SystemExit(f"Rejected: {exc}") from exc
