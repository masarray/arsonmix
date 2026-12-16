# SPDX-License-Identifier: AGPL-3.0-only
"""Stage pinned CEF files plus exact-source broker, then verify the actual FIELD zip."""
import argparse
import hashlib
import json
import shutil
import zipfile
from pathlib import Path


def digest(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def main():
    p = argparse.ArgumentParser()
    for name in ("sdk", "build", "dist"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--zip", type=Path) # Official publisher builds only the final core/Browser pair.
    p.add_argument("--source", required=True)
    p.add_argument("--sdk-sha", required=True)
    p.add_argument("--receipt", type=Path, required=True)
    p.add_argument("--ad-filter-notices", type=Path)
    a = p.parse_args()
    root = a.dist / "BrowserRuntime"
    if root.exists():
        raise SystemExit("BrowserRuntime already exists")
    manifest = json.loads((a.dist / "BUILD_PROVENANCE.json").read_text(encoding="utf-8-sig"))
    if manifest["sourceCommit"] != a.source:
        raise SystemExit("Mixer source mismatch")
    if manifest.get("browserRuntimeDelivery") != "REQUIRED_PENDING_STAGE":
        raise SystemExit("Missing explicit Browser runtime staging contract")
    receipt = json.loads(a.receipt.read_text(encoding="utf-8"))
    if not all(receipt.get(k) is True for k in ("pass", "actualCefFrame", "pointerInput", "pcmCaptured", "resize", "hideShowSameProcess", "cleanExit", "jobLimits", "heartbeatStall", "forcedTreeExit", "micContinued", "sameProfileRestart", "zoomReadbackReset", "hiddenPcmContinued", "closeMicContinued", "closeTreeAndWorkerReaped")):
        raise SystemExit("Missing real broker workspace proof")
    root.mkdir()
    inventory = {}
    for src in sorted(a.build.rglob("*")):
        if not src.is_file():
            continue
        rel = src.relative_to(a.build)
        key = rel.as_posix()
        if key == "ArSonBrowser.exe":
            pinned = a.sdk / "Release" / "bootstrap.exe"
        elif key == "ArSonBrowser.dll":
            pinned = src
        else:
            pinned = next((x for x in (a.sdk / "Release" / rel, a.sdk / "Resources" / rel) if x.is_file()), None)
            if pinned is None or src.suffix.lower() in (".lib", ".pdb", ".exp", ".ilk"):
                continue
            if key == "bootstrap.exe":
                continue
        if digest(src) != digest(pinned):
            raise SystemExit("CEF payload mismatch: " + key)
        dst = root / rel
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(src, dst)
        inventory[key] = digest(dst)
    required = {"ArSonBrowser.exe", "ArSonBrowser.dll", "libcef.dll", "icudtl.dat", "resources.pak"}
    if required - inventory.keys() or not any(k.startswith("locales/") and k.endswith(".pak") for k in inventory):
        raise SystemExit("Incomplete browser runtime: " + str(required - inventory.keys()))
    shutil.copyfile(a.sdk / "LICENSE.txt", root / "CEF-LICENSE.txt")
    inventory["CEF-LICENSE.txt"] = digest(root / "CEF-LICENSE.txt")
    if a.ad_filter_notices:
        if receipt.get("adFilterTogglePreservedPcm") is not True:
            raise SystemExit("Missing ad filter live PCM toggle proof")
        if not a.ad_filter_notices.is_file():
            raise SystemExit("Missing ad filter notices")
        dst = root / "AD-FILTER-NOTICES.txt"
        shutil.copyfile(a.ad_filter_notices, dst)
        inventory[dst.name] = digest(dst)
    provenance = root / "CEF_RUNTIME_PROVENANCE.json"
    provenance.write_text(json.dumps({"sourceCommit": a.source, "sdkSha256": a.sdk_sha, "files": inventory, "workspaceReceipt": receipt}, indent=2) + "\n", encoding="utf-8")
    manifest["browserRuntimeDelivery"] = "VERIFIED"
    manifest["browserRuntime"] = {"sourceCommit": a.source, "sdkSha256": a.sdk_sha, "manifestSha256": digest(provenance), "physicalFat": "PENDING"}
    (a.dist / "BUILD_PROVENANCE.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    if a.zip is None:
        print("BROWSER_RUNTIME_STAGED", a.source, len(inventory))
        return
    files = {f.relative_to(a.dist).as_posix(): f for f in a.dist.rglob("*") if f.is_file()}
    with zipfile.ZipFile(a.zip, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3, allowZip64=True) as z:
        for key, path in sorted(files.items()):
            z.write(path, key)
    with zipfile.ZipFile(a.zip) as z:
        if len(z.namelist()) != len(files) or set(z.namelist()) != files.keys():
            raise SystemExit("FIELD ZIP file inventory mismatch")
        for key, path in files.items():
            with z.open(key) as f:
                if hashlib.file_digest(f, "sha256").hexdigest() != digest(path):
                    raise SystemExit("FIELD ZIP digest mismatch: " + key)
    print("BROWSER_V8_FIELD_ZIP_VERIFIED", a.source, digest(a.zip), len(files))


if __name__ == "__main__":
    main()
