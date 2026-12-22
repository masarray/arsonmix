"""Stage or verify the exact Native Beta.10 manual prerelease bundle."""
import json
import shutil
import sys
from pathlib import Path
from zipfile import ZipFile

from release_trust_manifest import BROWSER_SDK

# Exact RC workflow and approved two-entry FactoryFX lock, not legacy M9 inventory.
NATIVE_EXTERNAL = (
    ('AntiVals', 'masarray/antivals', '2b40b1b94d6c47065a8d1c66e4bc3ddd16898910'),
    ('JUCE', 'juce-framework/JUCE', '91ad83ae34a81e0833b1a2b0866f54846370ae53'),
    ('ArSonComp', 'masarray/arson-comp', 'b1a8452a238bb237215788ed71b19e6e9d6c5f68'),
    ('ArSonVerb', 'masarray/arsonverb', '4c65f369348790bb6da7465deaffc2b3921fdeee'),
)
from verify_native_beta10_receipt import PIN, SETUP, MANIFEST, MIGRATION, sha, verify

TAG = "v0.5.0-beta.10"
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
        "schema": "arsonmix.native-beta10-corresponding-source.v1",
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
        "schema": "arsonmix.native-beta10-release-custody.v1",
        "tag": TAG, "sourceCommit": PIN["source"], "installerSha256": PIN["setup"],
        "candidateArchiveSha256": PIN["archive"],
        "candidateRun": 51185232526, "candidateArtifact": 17601183826,
        "scope": "manual Windows public prerelease",
        "browserRuntimeIntegrityScanRun": 51186685728,
        "browserRuntimeArtifact": 17601393544,
        "browserRuntimeDllSha256": "5d0d10b7f7fe8733a6588160c482442c827c80f84103d5c8966e5a4aa380938f",
        "uiQualificationRun": 51192012461,
        "uiQualificationSource": "7f63eca8966605dc97223fcc8e77b8242fa57aac",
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
    print("Native Beta.10 remote asset custody verified")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "stage":
        stage(Path(sys.argv[2]), Path(sys.argv[3]))
    elif len(sys.argv) == 5 and sys.argv[1] == "check-remote" and sys.argv[4] in ("draft", "public"):
        check_remote(Path(sys.argv[2]), json.loads(Path(sys.argv[3]).read_text()), sys.argv[4] == "draft")
    else:
        raise SystemExit("Specify stage ARCHIVE FOLDER or check-remote FOLDER JSON draft|public")
