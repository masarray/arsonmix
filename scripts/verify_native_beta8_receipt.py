"""Verify immutable Beta.8 candidate evidence before any publication action."""
import hashlib
import json
import sys
from pathlib import Path
from zipfile import ZipFile

PIN = {
    "source": "73bf4fafe67c4d51a89259c2a6efad0b3c483ff2",
    "archive": "e966d7ee0c5ccf6571fb3a11f159fb0e3f96ff5ce85a278f0cd4817ee87811e2",
    "setup": "729309276486884e54ac3481b3b49bf2f6718c3246fc8eb5aec91f1bfcf493f5",
    "app": "d60ad72ca8ed4d681e2824e6c4cd3e5ee1fdd53b22896aa63be9b5dafa8fcf55",
    "cef": "a3601a50da78181cb0d4f3bcb75028d6155eb293b69f78bccd044732eaf50c88",
    "baseline": "9f851252466b5bdd96c0fbaef2743ee2e6f627ecb8b0ccdf31b6c109a134e64b"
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
                "sourceCommit": pin["source"], "appVersion": "0.5.0-beta.8",
                "installerSha256": pin["setup"], "guiSha256": pin["app"],
                "browserRuntimeManifestSha256": pin["cef"],
                "browserRuntimeInstall": "VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE",
                "factoryFxInstall": "VERIFIED_LOCK_AND_RESOURCE_HASHES_FRESH_AND_UPGRADE",
                "factoryFxInstalledScanCount": 3,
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
                "baselineTag": "v0.5.0-beta.7",
                "baselineSourceCommit": "6bd288539a928b919f3eeb5cbf06ee0865490bca",
                "baselineInstallerSha256": pin["baseline"], "candidateSourceCommit": pin["source"],
                "candidateInstallerSha256": pin["setup"], "installedNativeGui": "READY_NO_AUDIO",
                "preservedUserFiles": True, "manualRollback": True,
                "manualRollbackMethod": "UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA7",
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
