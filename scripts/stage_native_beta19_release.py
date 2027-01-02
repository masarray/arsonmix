"""Stage or verify the exact Native Beta.19 manual prerelease bundle."""
import json
import shutil
import sys
from pathlib import Path
from zipfile import ZipFile

BROWSER_SDK = '4220c0606d745d0b1e2f0e268dedb98843137e22466efde4e190094d9ea89699'

# Exact RC workflow and approved two-entry FactoryFX lock, not legacy M9 inventory.
NATIVE_EXTERNAL = (
    ('AntiVals', 'masarray/antivals', '01f175289d82bb00a3b325c1d8de8159623015cd'),
    ('JUCE', 'juce-framework/JUCE', '91ad83ae34a81e0833b1a2b0866f54846370ae53'),
    ('ArSonComp', 'masarray/arson-comp', 'b1a8452a238bb237215788ed71b19e6e9d6c5f68'),
    ('ArSonVerb', 'masarray/arsonverb', '4c65f369348790bb6da7465deaffc2b3921fdeee'),
)
from verify_native_beta19_receipt import PIN, SETUP, MANIFEST, MIGRATION, sha, verify

TAG = "v0.5.0-beta.19"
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
        "schema": "arsonmix.native-beta19-corresponding-source.v1",
        "tag": TAG, "sourceCommit": PIN["source"],
        "components": [{"name": name, "commit": commit,
                        "source": f"https://github.com/{repo}/archive/{commit}.tar.gz"}
                       for name, repo, commit in (("ArSonMix", "masarray/arsonmix", PIN["source"]), *NATIVE_EXTERNAL)],
        "buildRecipe": tree + "/.github/workflows/native-mixer-hardware.yml",
        "licenseNotices": tree + "/LICENSE-NOTICE.txt",
        "factoryLock": tree + "/config/factoryfx-approved-releases.json",
        "browserRuntime": {
            "cefSdkSha256": BROWSER_SDK,
            "cefSource": "https://github.com/chromiumembedded/cef/tree/ee5e2fa",
            "chromiumSource": "https://chromium.googlesource.com/chromium/src/+/refs/tags/156.0.8078.149/",
            "profile": "STANDARD_CEF_NO_EXPERIMENTAL_SHIELDS",
            "notices": "CEF notices are installed with BrowserRuntime.",
        },
    })
    write_json(out, "RELEASE_CUSTODY.json", {
        "schema": "arsonmix.native-beta19-release-custody.v1",
        "tag": TAG, "sourceCommit": PIN["source"], "installerSha256": PIN["setup"],
        "candidateArchiveSha256": PIN["archive"],
        "candidateRun": 53100492590, "candidateArtifact": 18387570836,
        "scope": "manual Windows public prerelease",
        "exactFxCTestArtifact": 18387043049,
        "exactFxCTestArchiveSha256": "70263d888bf86800509a6e107525cb92306584349005a90f53ebb977c9baa420",
        "exactFxCTestScope": "TARGETED_TWELVE_P0_CTESTS_NOT_FULL_CTEST",
        "exactFxCTestResult": "PASS",
        "applicationInputProcessIsolation": "NOT_RUN_NO_SUPPORTED_HOST_ENDPOINT",
        "browserPlaybackSoakLateRenderQuanta": 1,
        "browserPlaybackSoakMaxMainContributionGapMs": 47,
        "browserRuntimeIntegrityScanRun": 53101048783,
        "browserRuntimeArtifact": 18384949642,
        "browserRuntimeDllSha256": "d77edf738330ba0553f0d3d5717619ae69657a07641b495b34b57e14ffd387fd",
        "appProtectedScanRun": 53103568126,
        "appArtifact": 18387281825,
        "appExeSha256": PIN["app"],
        "setupProtectedScanRun": 53103940139,
        "protectedScanSignatures": "1.469.66.0 (Runtime, app, Setup)",
        "browserRuntimeManifestSha256": PIN["cef"],
        "browserRuntimeProfile": "STANDARD_CEF_NO_EXPERIMENTAL_SHIELDS",
        "migrationBaselineProtectedScanRuns": [52273891337, 52276728349, 52277623564],
        "uiQualificationRun": 53100783557,
        "uiQualificationSource": "f84d8953051905c51b3686507a317512fe02f84f",
        "browserPlaybackSoakRun": 53101414360,
        "browserPlaybackSoakQualificationSource": "494848a11dd8a0418ca73b6deb92fecd6b09a56b",
        "browserPlaybackSoakScope": "exact stock CEF artifact, 1800s synthetic PCM + viewport, independent MIC graph; not live YouTube or physical hardware",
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
    print("Native Beta.19 remote asset custody verified")


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "stage":
        stage(Path(sys.argv[2]), Path(sys.argv[3]))
    elif len(sys.argv) == 5 and sys.argv[1] == "check-remote" and sys.argv[4] in ("draft", "public"):
        check_remote(Path(sys.argv[2]), json.loads(Path(sys.argv[3]).read_text()), sys.argv[4] == "draft")
    else:
        raise SystemExit("Specify stage ARCHIVE FOLDER or check-remote FOLDER JSON draft|public")
