"""Verify immutable Beta.7 candidate evidence before any publication action."""
import hashlib
import json
import sys
from pathlib import Path
from zipfile import ZipFile

PIN = {
    "source": "6bd288539a928b919f3eeb5cbf06ee0865490bca",
    "archive": "093a80f7438fb5b196c710f7f4139c4b67f31229cfef88d4591b6a13c1313059",
    "setup": "9f851252466b5bdd96c0fbaef2743ee2e6f627ecb8b0ccdf31b6c109a134e64b",
    "app": "039827b6546b582089e388e500f80fbfe8cfddbc46426569ac4de98819175ece",
    "cef": "3239ddc240d7c1a0777aa93725507c9bc358cc72ce87e48406aa37900dbcc445",
    "baseline": "5a3e080ad170a88a7c3cf96a1fd713f6e872fc595d53a89ad007650e3667be66"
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
                "sourceCommit": pin["source"], "appVersion": "0.5.0-beta.7",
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
                "baselineTag": "v0.5.0-beta.6",
                "baselineSourceCommit": "b12142f5a624602f5425817a5aa738a211a340bc",
                "baselineInstallerSha256": pin["baseline"], "candidateSourceCommit": pin["source"],
                "candidateInstallerSha256": pin["setup"], "installedNativeGui": "READY_NO_AUDIO",
                "preservedUserFiles": True, "manualRollback": True,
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
