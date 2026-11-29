"""Offline preflight of the real Cloudflare post-assembly pipeline.

The generated test-only download catalog lives only inside TemporaryDirectory;
the assembled CI dist-pages is not hydrated or published by this script.
"""
import os
from pathlib import Path
import shutil
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from build_cloudflare_pages import public_url, stage_and_validate, write_catalog
from test_release_catalog import release


def main():
    source = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "dist-pages"
    if not (source / "preview/build.json").is_file():
        raise SystemExit("Assemble exact-head Pages before preflight")
    env = dict(os.environ)
    env["ARSONMIX_PUBLIC_URL"] = public_url(env)
    env.pop("GITHUB_TOKEN", None)
    # Exercise all three hydrated OS cards with synthetic signed-metadata
    # fixtures from the existing release-contract suite. Never ship these.
    sample = release(suffixes=[
        ("Windows-x64-Setup.zip", "INSTALLER_PROVENANCE.json"),
        ("Linux-x86_64.AppImage", "LINUX_PROVENANCE.json"),
        ("macOS-universal.dmg", "MACOS_PROVENANCE.json"),
    ])

    def fixture_writer(path):
        def no_network():
            raise AssertionError("offline preflight must not query a live fallback")
        return write_catalog(path, fetch=lambda: [sample],
                             snapshot_fetch=no_network, pause=lambda _: None)

    with tempfile.TemporaryDirectory(prefix="arsonmix-pages-preflight-") as tmp:
        target = Path(tmp) / "site"
        shutil.copytree(source, target)
        stage_and_validate(target, env, "offline-preflight", fixture_writer)
        assert "X-Robots-Tag: noindex" in (target / "_headers").read_text("utf-8")
    print("ARSONMIX_PAGES_PREFLIGHT_PASS (offline fixture; not a deployment)", flush=True)


if __name__ == "__main__":
    main()
