# SPDX-License-Identifier: AGPL-3.0-only
"""Produce bundled notices from the exact, locked Cargo registry dependencies."""
from pathlib import Path
import json
import os
import subprocess
import sys
from assemble_easylist import REVISION

def main():
    output = Path(sys.argv[1])
    data = json.loads(subprocess.check_output(
        ["cargo", "metadata", "--locked", "--format-version=1"], encoding="utf-8"))
    notices = [
        "ArSonMix Browser ad filtering (not the full Brave Shields feature).",
        "EasyList authors, https://easylist.to/.",
        f"Source: https://github.com/easylist/easylist/tree/{REVISION}",
        "ArSonMix combines EasyList network sections and compiles them into a local ruleset.",
        "EasyList licensed CC BY-SA 3.0: https://creativecommons.org/licenses/by-sa/3.0/legalcode",
        "Unmodified Brave adblock-rust source: https://crates.io/crates/adblock/0.13.7",
    ]
    if "--official-profile" in sys.argv[2:]:
        notices = [
            "ArSonMix Browser: classified Brave Standard network filtering, including Brave's YouTube first-party policy, and CSS.",
            "This is not Brave Browser or the full Brave Shields product.",
            "Brave adblock-rust source (MPL-2.0): https://crates.io/crates/adblock/0.13.7",
            "Brave upstream filter list and resource source: https://github.com/brave/adblock-lists and https://github.com/brave/adblock-resources",
            "The exact compiled upstream component data, catalogue and source URLs are retained in AD-FILTER-SOURCES.zip.",
            "EasyList / EasyPrivacy contributors: https://easylist.to/ ; CC BY-SA 3.0 / GPL-3.0.",
            "Fanboy filter lists: https://fanboy.co.nz/ ; uBlock Origin filters/resources: https://github.com/uBlockOrigin/uAssets ; GPL-3.0.",
            "URLhaus filter sources: https://gitlab.com/malware-filter/urlhaus-filter",
            "License texts: https://www.mozilla.org/MPL/2.0/ ; https://www.gnu.org/licenses/gpl-3.0.html ; https://creativecommons.org/licenses/by-sa/3.0/legalcode",
            "Original component bytes and corresponding upstream attribution are preserved; this FIELD artifact is not authorization for public redistribution.",
        ]
    if os.environ.get("ARMIX_PHISHING_SOURCE"):
        from prepare_phishing_domains import REV as PHISH_REV, SHA256 as PHISH_SHA
        notices.extend(["Local exact-domain phishing/scam protection; not Google Safe Browsing or full Brave protection.",
            f"PhishDestroy curated active source: https://github.com/phishdestroy/destroylist/tree/{PHISH_REV}/rootlist/formats/primary_active",
            f"Pinned SHA-256: {PHISH_SHA}", "MIT License\n\nCopyright (c) 2019 PhishDestroy\n\nPermission is hereby granted, free of charge, to any person obtaining a copy\nof this software and associated documentation files (the \"Software\"), to deal\nin the Software without restriction, including without limitation the rights\nto use, copy, modify, merge, publish, distribute, sublicense, and/or sell\ncopies of the Software, and to permit persons to whom the Software is\nfurnished to do so, subject to the following conditions:\n\nThe above copyright notice and this permission notice shall be included in all\ncopies or substantial portions of the Software.\n\nTHE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR\nIMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,\nFITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE\nAUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER\nLIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,\nOUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE\nSOFTWARE.\n"])
    for package in sorted(data["packages"], key=lambda x: x["name"]):
        if not package["source"]:
            continue
        name, version = package["name"], package["version"]
        notices.append(f"\n--- {name} {version} / {package['license']} ---")
        notices.append(f"https://crates.io/crates/{name}/{version}")
        root = Path(package["manifest_path"]).parent
        for path in sorted(root.iterdir()):
            if path.is_file() and path.name.upper().startswith(("LICENSE", "LICENCE", "COPYING", "NOTICE", "UNLICENSE", "COPYRIGHT")):
                notices.append(path.read_text(encoding="utf-8", errors="replace"))
    output.write_text("\n".join(notices) + "\n", encoding="utf-8")

if __name__ == "__main__":
    main()
