"""Stage or verify the exact Native Beta.11 manual prerelease bundle."""
import json
import shutil
import sys
from pathlib import Path
from zipfile import ZipFile

from release_trust_manifest import BROWSER_SDK

# Exact RC workflow and approved two-entry FactoryFX lock, not legacy M9 inventory.
NATIVE_EXTERNAL = (
    ('AntiVals', 'masarray/antivals', 'cbd11c23359321d4736fc7778b8d7129dab8f73e'),
    ('JUCE', 'juce-framework/JUCE', '91ad83ae34a81e0833b1a2b0866f54846370ae53'),
    ('ArSonComp', 'masarray/arson-comp', 'b1a8452a238bb237215788ed71b19e6e9d6c5f68'),
    ('ArSonVerb', 'masarray/arsonverb', '4c65f369348790bb6da7465deaffc2b3921fdeee'),
)
from verify_native_beta11_receipt import PIN, SETUP, MANIFEST, MIGRATION, sha, verify

TAG = "v0.5.0-beta.11"
INSTALLER = f"ArSonMix-{TAG}-Windows-x64-Setup.exe"
FILES = (INSTALLER, MANIFEST, "NATIVE_INSTALLER_MIGRATION.json",
         "CORRESPONDING_SOURCE.json", "RELEASE_CUSTODY.json")


def hash_file(path):
    with path.open("rb") as f:
        return sha(f)


def write_json(out, name, obj):
    (out / name).write_text(json.dumps(obj, indent=2) + "\n", encoding="utf-8")


def stage(archive, out):
    verify(archive)
    out.mkdir(exist_ok=False)
    with ZipFile(archive) as z:
        with z.open(SETUP) as src, (out / INSTALLER).open("xb") as dst:
            shutil.copyfileobj(src, dst, 1024 * 1024)
        (out / MANIFEST).write_bytes(z.read(MANIFEST))
        (out / "NATIVE_INSTALLER_MIGRATION.json").write_bytes(z.read(MIGRATION))
    if hash_file(out / INSTALLER) != PIN["setup"]:
        raise ValueError("Staged installer hash differs from tested bytes")
    tree = f"https://github.com/masarray/arsonmix/blob/{PIN['source']}"
    write_json(out, "CORRESPONDING_SOURCE.json", {
        "schema": "arsonmix.native-beta11-corresponding-source.v1",
        "tag": TAG, "sourceCommit": PIN["source"],
        "components": [{"name": name, "commit": commit,
                        "source": f"https://github.com/{repo}/archive/{commit}.tar.gz"}
                       for name, repo, commit in (("ArSonMix", "masarray/arsonmix", PIN["source"]), *NATIVE_EXTERNAL)],
        "buildRecipe": tree + "/.github/workflows/native-mixer-hardware.yml",
        "licenseNotices": tree + "/LICENSE-NOTICE.txt",
        "factoryLock": tree + "/config/factoryfx-approved-releases.json",
        "browserRuntime": {
            "cefSdkSha256": BROWSER_SDK,
            "cefSource": "https://github.com/chromiumembedded/cef/tree/69a489b",
            "chromiumSource": "https://chromium.googlesource.com/chromium/src/+/refs/tags/156.0.8078.129/",
            "adFilterSourceAndLicenses": tree + "/tools/browser-source-probe",
            "notices": "CEF and ad-filter notices are installed with BrowserRuntime.",
        },
    })
    write_json(out, "RELEASE_CUSTODY.json", {
        "schema": "arsonmix.native-beta11-release-custody.v1",
        "tag": TAG, "sourceCommit": PIN["source"], "installerSha256": PIN["setup"],
        "candidateArchiveSha256": PIN["archive"],
        "candidateRun": 51205072005, "candidateArtifact": 17610767042,
        "scope": "manual Windows public prerelease",
        "browserRuntimeIntegrityScanRun": 51206885009,
        "browserRuntimeArtifact": 17608119368,
        "browserRuntimeDllSha256": "78a2a5fda993e769dde6e4911307d83d2560864072081f0a2ca3df25faaf4558",
        "uiQualificationRun": 51205653616,
        "uiQualificationSource": "0fb1153ba2e01e0d08ba94efa551faa36a7450fd",
        "hardwareFat": "PENDING", "automaticUpdate": False,
    })
    (out / "SHA256SUMS.txt").write_text(
        "".join(f"{hash_file(out / f)}  {f}\n" for f in sorted(FILES)), encoding="ascii")


def check_remote(folder, remote, draft):
    if (not isinstance(remote, dict) or remote.get("tag_name") != TAG or
            remote.get("target_commitish") != PIN["source"] or
            remote.get("draft") is not draft or remote.get("prerelease") is not True):
        raise ValueError("Release identity or lifecycle state mismatch")
    expected = {name: "sha256:" + hash_file(folder / name)
                for name in (*FILES, "SHA256SUMS.txt")}
    assets = remote.get("assets", [])
    received = {a.get("name"): a.get("digest") for a in assets if a.get("state") == "uploaded"}
    if len(assets) != len(expected) or received != expected:
        raise ValueError("Remote release assets do not match staged names and digests")
    print("Native Beta.11 remote asset custody verified")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "stage":
        stage(Path(sys.argv[2]), Path(sys.argv[3]))
    elif len(sys.argv) == 5 and sys.argv[1] == "check-remote" and sys.argv[4] in ("draft", "public"):
        check_remote(Path(sys.argv[2]), json.loads(Path(sys.argv[3]).read_text()), sys.argv[4] == "draft")
    else:
        raise SystemExit("Specify stage ARCHIVE FOLDER or check-remote FOLDER JSON draft|public")
