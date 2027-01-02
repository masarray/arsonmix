"""Publish a strict static catalog from verified GitHub Release assets.

The browser first loads this same-origin catalog and may recover via the public
GitHub Releases API when Pages is stale. Never point to Actions artifacts or
unverified / absent OS binaries.
"""
import argparse
import json
from datetime import datetime, timedelta, timezone
from html import escape
import os
import re
import sys
import urllib.error
import urllib.request
from pathlib import Path

REPO = "masarray/arsonmix"
API = f"https://api.github.com/repos/{REPO}/releases?per_page=100"
TAG = re.compile(r"^v\d+\.\d+\.\d+(?:-(?:alpha|beta|rc)\.\d+)?$")
DIGEST = re.compile(r"^sha256:([a-f0-9]{64})$")
SHA = re.compile(r"^[a-f0-9]{40}$")
SUFFIXES = {
    # Prefer the verified installer ZIP, with Setup EXE for older releases.
    "windows": ("Windows-x64-Setup.zip", "Windows-x64-Setup.exe"),
    "linux": ("Linux-x86_64.AppImage", "Linux-x86_64.tar.gz"),
    "macos": ("macOS-universal.dmg", "macOS-arm64.dmg", "macOS-x64.dmg"),
}
PROVENANCE = {
    "windows": "INSTALLER_PROVENANCE.json",
    "linux": "LINUX_PROVENANCE.json",
    "macos": "MACOS_PROVENANCE.json",
}


def signed_asset(asset, name, tag, binary=False):
    if not isinstance(asset, dict) or asset.get("name") != name:
        return False
    if asset.get("state") != "uploaded" or type(asset.get("size")) is not int:
        return False
    if asset["size"] < (2_097_152 if binary else 1):
        return False
    if not isinstance(asset.get("digest"), str) or not DIGEST.fullmatch(asset["digest"]):
        return False
    url = f"https://github.com/{REPO}/releases/download/{tag}/{name}"
    return asset.get("browser_download_url") == url


def release_sort_key(release):
    """Version order, not just upload timestamps (backfilled assets are common).

    Pre-releases are ordered alpha -> beta -> rc -> stable inside each version.
    Exact tag and GitHub asset digest guards still apply during selection.
    """
    if not isinstance(release, dict):
        return (-1, -1, -1, -1, -1, "")
    match = re.fullmatch(
        r"v(\d+)\.(\d+)\.(\d+)(?:-(alpha|beta|rc)\.(\d+))?",
        release.get("tag_name") if isinstance(release.get("tag_name"), str) else "",
    )
    if not match:
        return (-1, -1, -1, -1, -1, "")
    major, minor, patch, stage, sequence = match.groups()
    stage_number = {"alpha": 0, "beta": 1, "rc": 2, None: 3}[stage]
    return (int(major), int(minor), int(patch), stage_number,
            int(sequence) if sequence else 0, release.get("published_at") or "")


# Count only release packages of the app itself, not runtime add-ons or metadata.
DOWNLOAD_SUFFIXES = (*SUFFIXES["windows"], *SUFFIXES["linux"],
                     *SUFFIXES["macos"], "Windows-x64-Portable.zip")


def app_downloads(releases):
    counted = {}
    for release in releases:
        if not isinstance(release, dict) or release.get("draft") is not False:
            continue
        tag, assets = release.get("tag_name"), release.get("assets")
        if not isinstance(tag, str) or not TAG.fullmatch(tag) or not isinstance(assets, list):
            continue
        names = {f"ArSonMix-{tag}-{suffix}" for suffix in DOWNLOAD_SUFFIXES}
        for asset in assets:
            if not isinstance(asset, dict):
                continue
            name, count = asset.get("name"), asset.get("download_count")
            if (isinstance(name, str) and name in names and
                    signed_asset(asset, name, tag, binary=True) and
                    type(count) is int and 0 <= count <= 2**53 - 1):
                key = (tag, name)
                counted[key] = max(counted.get(key, 0), count)
    total = sum(counted.values())
    return total if 0 < total <= 2**53 - 1 else None


def valid_release_time(value):
    if not isinstance(value, str) or not re.fullmatch(r"\d{4}-\d\d-\d\dT\d\d:\d\d:\d\dZ", value):
        return False
    try:
        datetime.fromisoformat(value.replace("Z", "+00:00"))
        return True
    except ValueError:
        return False


def platform_release_time(release, binary, platform):
    """The tag becomes public once published; appended native ports have their own upload time."""
    published = release["published_at"]
    names = {binary["name"], PROVENANCE[platform]}
    if platform != "windows":
        names.update({"SHA256SUMS-Linux.txt" if platform == "linux" else "SHA256SUMS-macOS.txt",
                      f"RELEASE_TRUST-{platform}.json"})
    appended = []
    for asset in release["assets"]:
        if not isinstance(asset, dict) or asset.get("name") not in names:
            continue
        if not signed_asset(asset, asset["name"], release["tag_name"]):
            continue
        created, updated = asset.get("created_at"), asset.get("updated_at")
        if valid_release_time(created) and created > published:
            appended.append(updated if valid_release_time(updated) and updated >= created else created)
    return max([published, *appended])


def format_release_date(published, indonesia=False):
    instant = datetime.fromisoformat(published.replace("Z", "+00:00"))
    if indonesia:
        instant = instant.astimezone(timezone(timedelta(hours=7)))
    months = ("Jan Feb Mar Apr Mei Jun Jul Agu Sep Okt Nov Des" if indonesia else
              "Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec").split()
    return (f"{'Rilis' if indonesia else 'Released'} {instant.day} {months[instant.month - 1]} "
            f"{instant.year} · {instant:%H:%M} {'WIB' if indonesia else 'UTC'}")


def catalog(releases):
    if not isinstance(releases, list):
        raise ValueError("Release API response must be an array")
    selected = {key: None for key in SUFFIXES}
    # Newest valid VERSION per OS. A backfilled older upload cannot displace
    # a more recent alpha; direct EXE takes priority over ZIP within one tag.
    ordered = sorted((r for r in releases if isinstance(r, dict)),
                     key=release_sort_key, reverse=True)
    for release in ordered:
        if release.get("draft"):
            continue
        tag, assets = release.get("tag_name"), release.get("assets")
        if (not isinstance(tag, str) or not TAG.fullmatch(tag) or
                not isinstance(assets, list) or
                not valid_release_time(release.get("published_at")) or
                not isinstance(release.get("target_commitish"), str) or
                not SHA.fullmatch(release["target_commitish"])):
            continue
        native_only = tag == "v0.5.0-beta.17"
        synced = tag in ("v0.5.0-beta.18", "v0.5.0-beta.19", "v0.5.0-beta.20")
        sync_source, sync_setup = (("e097954190fc27fc5e437200efc12c635c8e9d0a", "sha256:9170df7bf2026ad09a697aaa7b73db5cd0eb7d5b1aea46001e76f97de1f937d0") if tag == "v0.5.0-beta.20" else ("f84d8953051905c51b3686507a317512fe02f84f", "sha256:db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc") if tag == "v0.5.0-beta.19" else ("e69d917573330e4532c0375e8d79beec0e539538", "sha256:f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f"))
        if synced:
            setup = [a for a in assets if signed_asset(a, f"ArSonMix-{tag}-Windows-x64-Setup.exe", tag, binary=True)]
            if (release["target_commitish"] != sync_source or not release.get("prerelease") or
                    len(setup) != 1 or setup[0]["digest"] != sync_setup or
                    any(sum(signed_asset(a, name, tag) for a in assets) != 1 for name in ("CORRESPONDING_SOURCE.json", "NATIVE_INSTALLER_MIGRATION.json", "RELEASE_CUSTODY.json", "INSTALLER_PROVENANCE.json"))):
                continue
        if native_only and (release["target_commitish"] != "4105366b03eb4f3070d473c81cc837e4d79c35d4" or not release.get("prerelease")):
            continue
        if not native_only and sum(signed_asset(a, "SHA256SUMS.txt", tag) for a in assets) != 1:
            continue
        for platform, suffixes in SUFFIXES.items():
            if native_only and platform == "windows":
                continue
            if native_only or (synced and platform != "windows"):
                sums = "SHA256SUMS-Linux.txt" if platform == "linux" else "SHA256SUMS-macOS.txt"
                if any(sum(signed_asset(a, name, tag) for a in assets) != 1 for name in (sums, f"RELEASE_TRUST-{platform}.json")):
                    continue
            if selected[platform] is not None:
                continue
            if sum(signed_asset(a, PROVENANCE[platform], tag) for a in assets) != 1:
                continue
            for suffix in suffixes:
                name = f"ArSonMix-{tag}-{suffix}"
                matched = [a for a in assets if signed_asset(a, name, tag, binary=True)]
                if len(matched) != 1:
                    continue
                a = matched[0]
                selected[platform] = {
                    "tag": tag, "name": name, "url": a["browser_download_url"],
                    "size": a["size"], "sha256": DIGEST.fullmatch(a["digest"]).group(1),
                    "prerelease": bool(release.get("prerelease")),
                    "publishedAt": platform_release_time(release, a, platform),
                }
                break
    return {"schemaVersion": 1, "platforms": selected, "appDownloads": app_downloads(releases)}



def replace_plain_text(html, opening, closing, text):
    # Match a stable template slot, not the copy that translators and editors change.
    slot = re.escape(opening) + r"[^<>]*" + re.escape(closing)
    result, count = re.subn(slot, lambda _: opening + escape(text) + closing, html)
    if count != 1:
        raise ValueError("Landing template slot changed: " + opening)
    return result


WINDOWS_HOLD_MARKER = '<body data-windows-security-hold="true">'
WINDOWS_MIN_MARKER = '<body data-windows-min-release="v0.5.0-beta.16">'
WINDOWS_MIN_RELEASE = "v0.5.0-beta.16"
BETA16_SETUP_SHA = "1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5"


def site_catalog(verified, html_source):
    """Withhold all Windows asset recommendations during an explicit site security hold."""
    if WINDOWS_HOLD_MARKER in html_source:
        return {**verified, "platforms": {**verified["platforms"], "windows": None}}
    if WINDOWS_MIN_MARKER in html_source:
        item = verified["platforms"]["windows"]
        if item is not None and (release_sort_key({"tag_name": item.get("tag")})[:5] <
                                 release_sort_key({"tag_name": WINDOWS_MIN_RELEASE})[:5] or
                                 (item.get("tag") == WINDOWS_MIN_RELEASE and
                                  (item.get("sha256") != BETA16_SETUP_SHA or
                                   item.get("name") != f"ArSonMix-{WINDOWS_MIN_RELEASE}-Windows-x64-Setup.exe"))):
            return {**verified, "platforms": {**verified["platforms"], "windows": None}}
    return verified


def hydrate_landing(html_source, verified):
    """Render verified download cards into deployed HTML, not the editable seed.

    The browser may later choose newer validated assets. This generated
    snapshot keeps all three OS download links usable without JavaScript and
    prevents a published package from being described as "NOT PUBLISHED".
    """

    if not isinstance(verified, dict) or verified.get("schemaVersion") != 1:
        raise ValueError("Invalid verified catalog for landing")
    platforms = verified.get("platforms")
    if not isinstance(platforms, dict) or set(platforms) != set(SUFFIXES):
        raise ValueError("Incomplete platform catalog")
    platforms = site_catalog(verified, html_source)["platforms"]
    rendered = html_source
    available = []
    for platform, suffixes in SUFFIXES.items():
        item = platforms[platform]
        marker = f'<article class="os-card" data-platform="{platform}">'
        if rendered.count(marker) != 1:
            raise ValueError("Landing requires exactly one source card: " + platform)
        left = rendered.index(marker)
        right = rendered.find("</article>", left)
        if right < 0:
            raise ValueError("Unterminated landing card: " + platform)
        right += len("</article>")
        card = rendered[left:right]
        if platform == "windows" and WINDOWS_HOLD_MARKER in html_source:
            card = card.replace('data-release-state>CHECKING</span>',
                                'data-release-state>SECURITY HOLD</span>', 1)
            card = card.replace('data-release-link href="#download" aria-disabled="true"',
                                'data-release-link aria-disabled="true" tabindex="-1"', 1)
            card = replace_plain_text(card, '<span data-link-label>', '</span>', "Download paused")
            card = replace_plain_text(card, '<div class="os-note" data-release-note>', '</div>',
                "Security review in progress. Older Windows downloads are not offered during this review.")
            rendered = rendered[:left] + card + rendered[right:]
            continue
        if item is None:
            continue  # Unknown remains CHECKING, never a fabricated download.
        if not isinstance(item, dict):
            raise ValueError("Malformed verified asset: " + platform)
        tag, name, url = item.get("tag"), item.get("name"), item.get("url")
        size, sha = item.get("size"), item.get("sha256")
        published = item.get("publishedAt")
        if (not isinstance(tag, str) or not TAG.fullmatch(tag) or
                not isinstance(name, str) or
                name not in (f"ArSonMix-{tag}-{suffix}" for suffix in suffixes) or
                url != f"https://github.com/{REPO}/releases/download/{tag}/{name}" or
                type(size) is not int or size < 2097152 or
                not isinstance(sha, str) or not re.fullmatch(r"[a-f0-9]{64}", sha) or
                type(item.get("prerelease")) is not bool or
                not valid_release_time(published)):
            raise ValueError("Unverified download cannot be embedded: " + platform)
        attrib = {
            "release-tag": tag, "release-name": name,
            "release-size": str(size), "release-sha256": sha,
            "release-prerelease": str(item["prerelease"]).lower(),
            "release-published-at": published,
        }
        additional = "".join(f' data-{key}="{escape(value, quote=True)}"'
                             for key, value in attrib.items())
        card = card.replace('class="os-card"', 'class="os-card is-available"', 1)
        card = card.replace(f'data-platform="{platform}"',
                            f'data-platform="{platform}"{additional}', 1)
        status = "FREE DOWNLOAD" if item["prerelease"] else "AVAILABLE"
        label = ("Download installer ZIP" if platform == "windows" and
                 name.endswith("-Setup.zip") else
                 "Download Windows installer" if platform == "windows" else
                 "Download for " + {"linux": "Linux", "macos": "macOS"}[platform])
        note = (tag + " · " + format(size / 1048576, ".1f") + " MB" +
                ({"alpha": " · Alpha preview", "beta": " · Public beta",
                  "rc": " · Release candidate"}.get(tag.partition("-")[2].partition(".")[0], "")
                 if item["prerelease"] else "") +
                (" · Extract ZIP, run Setup" if label == "Download installer ZIP" else ""))
        if tag in ("v0.5.0-beta.14", "v0.5.0-beta.16", "v0.5.0-beta.17", "v0.5.0-beta.18", "v0.5.0-beta.19", "v0.5.0-beta.20") and platform != "windows":
            note = tag + " · " + format(size / 1048576, ".1f") + " MB" + (
                " · Native preview · Ubuntu 24.04 · Extract and open" if platform == "linux" else
                " · Native preview · macOS 13.3+ target · Not notarized")
        changes = [
            ('data-release-state>CHECKING</span>',
             'data-release-state>' + status + '</span>'),
            ('data-release-link href="#download" aria-disabled="true"',
             'data-release-link href="' + escape(url, quote=True) +
             '" aria-label="Download verified ' + escape(name, quote=True) + '"'),
        ]
        for old, new in changes:
            if card.count(old) != 1:
                raise ValueError("Landing template changed at " + platform + ": " + old)
            card = card.replace(old, new, 1)
        card = replace_plain_text(card, '<span data-link-label>', '</span>', label)
        card = replace_plain_text(card, '<div class="os-note" data-release-note>', '</div>', note)
        date_slot = '<time class="os-release-date" data-release-date hidden></time>'
        if card.count(date_slot) != 1:
            raise ValueError("Landing release-date slot changed: " + platform)
        card = card.replace(date_slot, '<time class="os-release-date" data-release-date datetime="' +
                            escape(published, quote=True) + '">' + format_release_date(published) + '</time>', 1)
        rendered = rendered[:left] + card + rendered[right:]
        available.append((platform, tag))
    if available:
        opening = '<div id="release-summary" class="release-summary" role="status" aria-live="polite">'
        names = {"windows": "Windows", "linux": "Linux", "macos": "macOS"}
        msg = "Ready to download · " + " · ".join(
            names[platform] + " " + tag for platform, tag in available)
        rendered = replace_plain_text(rendered, opening, '</div>', msg)
    count = verified.get("appDownloads")
    marker = 'id="download-stat" hidden><strong data-download-count></strong>'
    if type(count) is int and 0 < count <= 2**53 - 1 and rendered.count(marker) == 1:
        rendered = rendered.replace(
            marker, f'id="download-stat"><strong data-download-count>{count:,}</strong>', 1)
    return rendered


def hydrate_landing_file(path, verified):
    landing = Path(path)
    landing.write_text(hydrate_landing(landing.read_text(encoding="utf-8"), verified),
                       encoding="utf-8")
    if (landing.parent / "id/index.html").is_file():
        from public_locale import publish_home_locale
        publish_home_locale(landing.parent)



def download_releases():
    headers = {"Accept": "application/vnd.github+json",
               "User-Agent": "ArSonMix-Pages-Release-Catalog/1"}
    if os.environ.get("GITHUB_TOKEN"):
        headers["Authorization"] = "Bearer " + os.environ["GITHUB_TOKEN"]
    releases = []
    for page in range(1, 11):
        with urllib.request.urlopen(
                urllib.request.Request(f"{API}&page={page}", headers=headers), timeout=20) as response:
            rows = json.load(response)
        if not isinstance(rows, list):
            raise ValueError("Release API response must be an array")
        releases.extend(rows)
        if len(rows) < 100:
            return releases
    raise ValueError("Release catalog exceeds the bounded page limit; incomplete totals are not published")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    parser.add_argument("--fixture", help="Offline fixture for deterministic tests")
    parser.add_argument("--landing", help="Optional built landing index.html to hydrate using this same verified catalog")
    args = parser.parse_args()
    data = json.loads(Path(args.fixture).read_text("utf-8")) if args.fixture else download_releases()
    approved = catalog(data)
    if not any(approved["platforms"].values()):
        raise ValueError("No verified published native assets; preserve the last deployed Pages site")
    if args.landing:
        approved = site_catalog(approved, Path(args.landing).read_text("utf-8"))
    output = Path(args.output)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(approved, sort_keys=True, indent=2) + "\n", encoding="utf-8")
    if args.landing:
        hydrate_landing_file(args.landing, approved)
    print("ARSONMIX_RELEASE_CATALOG_VERIFIED " + " ".join(
        key + "=" + (v["tag"] if v else "unavailable") for key, v in approved["platforms"].items()))


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, urllib.error.URLError) as exc:
        sys.exit("Release catalog build failed; preserve last deployed landing: " + str(exc))
