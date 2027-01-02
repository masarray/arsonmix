"""Real HTTP browser check: same-origin downloads.json cannot be fetched from file://."""
import json
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import re
from threading import Thread
from playwright.sync_api import sync_playwright

ROOT = Path(__file__).resolve().parents[1]
LANDING = ROOT / "dist-pages/index.html"
DOWNLOAD_PATTERN = "**/release-catalog.json*"
LIVE_PATTERN = re.compile(r"^https://api[.]github[.]com/repos/masarray/arsonmix/releases[?]per_page=40$")
OFFICIAL = "https://github.com/masarray/arsonmix/releases/download/v0.9.0/"


class QuietSiteHandler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT / "dist-pages"), **kwargs)

    def log_message(self, *args):
        pass


def check_release_navigation(page):
    # The collapsed compatibility details intentionally expose official notes,
    # checksums, licensing and rollback. This is not a platform download CTA.
    notes = page.locator(
        '.download-details a[href="https://github.com/masarray/arsonmix/releases"]'
    )
    assert notes.count() == 1
    # Chromium returns an empty innerText for descendants of closed <details>.
    # Assert exact DOM text, then exercise the real disclosure (also without JS).
    expected_label = "official release notes, portable packages and checksums"
    assert notes.text_content() == expected_label
    disclosure = page.locator("details.download-details")
    assert disclosure.count() == 1
    was_open = disclosure.get_attribute("open") is not None
    if not was_open:
        assert not notes.is_visible()
        disclosure.locator("summary").click()
    assert notes.is_visible()
    assert notes.inner_text() == expected_label
    if not was_open:
        disclosure.locator("summary").click()
        assert not notes.is_visible()
    assert notes.get_attribute("data-release-link") is None
    # No other GitHub release navigation or unverified direct asset may escape
    # the catalog-owned controls, even when downloads are unavailable.
    outside_catalog = page.locator(
        'a[href*="github.com/masarray/arsonmix/releases"]:not([data-release-link])'
    )
    assert outside_catalog.count() == 1
    assert page.locator(
        'a[data-release-link]:not(.os-card a[data-release-link])'
    ).count() == 0


def check_download_anchor(page):
    # Exercise the ordinary hash link, not JS scrolling or a synthetic download.
    page.locator("#hero-download").click()
    page.wait_for_url("**/#download")
    page.wait_for_function("""() => {
      const card = document.querySelector('#download .os-card[data-platform="windows"]');
      const button = card?.querySelector('[data-release-link]')?.getBoundingClientRect();
      if (!button) return false;
      const rect = card.getBoundingClientRect();
      const header = document.querySelector('.site-header').getBoundingClientRect();
      return rect.top >= header.bottom && rect.bottom <= innerHeight &&
        button.top >= header.bottom && button.bottom <= innerHeight &&
        Math.abs((rect.top + rect.bottom) / 2 - innerHeight / 2) < 72;
    }""", timeout=5000)
    page.evaluate("window.scrollTo({top:0, behavior:'instant'})")


def check_reflow(page):
    # Report actual overflowing DOM owners, not just a pixel count.
    geometry = page.evaluate("""() => {
        const width = document.documentElement.clientWidth;
        const offenders = [...document.querySelectorAll('body *')]
            .filter(el => el.getBoundingClientRect().width > 0)
            .map(el => ({element: el.tagName + '.' + (typeof el.className === 'string' ? el.className : ''),
                         right: el.getBoundingClientRect().right,
                         left: el.getBoundingClientRect().left}))
            .filter(el => el.right > width + 2 || el.left < -2).slice(0, 20);
        return {width, overflow: document.documentElement.scrollWidth - width, offenders};
    }""")
    assert geometry["overflow"] <= 2, f"Horizontal overflow: {geometry}"
    assert page.locator(".footer-inner>div").evaluate("el => el.scrollWidth <= el.clientWidth + 2")
    assert page.locator("#system-requirements").evaluate("el => el.scrollWidth <= el.clientWidth + 2")


def check_inter(page):
    result = page.evaluate("""async () => {
        const faces = await document.fonts.load("600 16px Inter");
        await document.fonts.ready;
        return {loaded:faces.some(f=>f.family==="Inter" && f.status==="loaded"),
                family:getComputedStyle(document.body).fontFamily,
                requests:performance.getEntriesByType("resource")
                    .filter(r=>r.name.endsWith("/fonts/InterVariable.woff2")).length};
    }""")
    assert result["loaded"] and result["family"].startswith("Inter"), result
    assert result["requests"] >= 1, result


def browser_check(page):
    check_inter(page)
    assert page.locator("#hero-download").evaluate("el => el.getBoundingClientRect().height >= 44")
    assert page.locator("#hero-download").evaluate("el => parseFloat(getComputedStyle(el).borderRadius) >= 8")
    assert page.locator(".visual-label").evaluate("el => getComputedStyle(el).display === 'flex'")
    assert page.locator(".visual-foot").evaluate("el => getComputedStyle(el).display === 'flex'")
    stage_top = page.locator(".app-shot").bounding_box()["y"]
    if page.viewport_size["width"] >= 1280:
        assert stage_top < 420, stage_top
    elif page.viewport_size["width"] >= 390 and page.viewport_size["width"] <= 440:
        assert stage_top < 540, stage_top
    assert page.locator("#hero-download").evaluate("el => getComputedStyle(el).whiteSpace === 'nowrap'")
    assert page.title() == "ArSonMix — Free and Open-Source Digital Mixer"
    assert "Windows" not in page.locator(".hero-brand-detail").inner_text()
    assert "Windows" not in page.locator(".availability-note").inner_text()
    assert page.locator("h1").count() == 1
    assert page.locator(".os-card").count() == 3
    requirements = page.locator("#system-requirements")
    assert requirements.is_visible()
    assert requirements.locator("tbody tr").count() == 8
    assert "4 GB" in requirements.inner_text() and "8 GB" in requirements.inner_text()
    assert requirements.locator("thead th").all_text_contents() == [
        "Component", "Minimum (estimated)", "Recommended"]
    assert "HDD or SSD" in requirements.inner_text()
    editions = page.locator(".download-intro").inner_text()
    assert "Linux and macOS are native mixer previews" in editions
    assert "The built-in Browser and some Windows features are not available" in editions
    assert "Release scans with Microsoft Defender active reported no detections" in editions
    assert "Notice for users of Beta.10 or Beta.11" not in page.locator("body").inner_text()
    assert page.get_by_role("heading", name="Karaoke with YouTube (Windows)", exact=True).is_visible()
    assert "Sample rate and buffer size are configurable in Audio Setup" in requirements.inner_text()
    assert "Audio setup" not in requirements.locator("tbody").inner_text()
    assert "kHz" not in requirements.locator("tbody").inner_text()
    assert "no ssd required" not in page.locator("body").inner_text().lower()
    assert "Free to download" in page.locator(".availability-note").inner_text()
    assert "little blue robot" in page.locator(".hero-assist").inner_text()
    robot = page.locator(".hero-assist img")
    assert robot.get_attribute("src") == "./media/audio-assistant.png"
    assert robot.evaluate("img => img.decode().then(() => img.naturalWidth === 128)")
    assert robot.evaluate("img => img.getBoundingClientRect().width === 38")
    assert page.locator('.hero a[href="#getting-started"]').is_visible()
    assert "Browser Runtime included in Setup" in requirements.inner_text()
    assert page.locator('.hero a[href="#system-requirements"]').is_visible()
    assert requirements.evaluate("el => el.scrollWidth <= el.clientWidth + 2")
    assert requirements.evaluate("el => document.querySelector('.os-grid').getBoundingClientRect().bottom <= el.getBoundingClientRect().top")

    assert page.locator(".app-shot img").count() == 1
    # A desktop product theatre must reserve substantially more width for the real mixer.
    if page.viewport_size["width"] >= 1280:
        assert page.locator(".app-shot").bounding_box()["width"] >= 1000
    viewer = page.locator("#showcase-viewer")
    assert not viewer.is_visible()
    opener = page.locator(".app-shot")
    opener.click()
    assert viewer.is_visible()
    assert page.locator("#showcase-count").inner_text() == "1 / 3"
    assert page.locator("#showcase-title").inner_text() == "Mixing console"
    page.locator("#showcase-image").evaluate("img => img.decode()")
    assert page.locator("#showcase-image").evaluate("img => img.naturalWidth == 1920")
    page.keyboard.press("ArrowRight")
    assert page.locator("#showcase-title").inner_text() == "WIRE routing & input gain"
    viewer.locator('[data-viewer-step="1"]').click()
    assert page.locator("#showcase-count").inner_text() == "3 / 3"
    assert viewer.locator('[data-viewer-step="1"]').is_disabled()
    assert page.locator("#showcase-original").get_attribute("href").endswith("/media/console-faders.jpg")
    page.keyboard.press("Escape")
    assert not viewer.is_visible()
    assert opener.evaluate("el => document.activeElement === el")
    page.locator('.gallery a[data-showcase="routing"]').click()
    assert page.locator("#showcase-count").inner_text() == "2 / 3"
    viewer.locator(".viewer-close").click()
    assert not viewer.is_visible()
    assert page.locator(".gallery img").count() == 2
    hero_image = page.locator(".app-shot img")
    assert hero_image.get_attribute("srcset").count(" 960w") == 1
    assert hero_image.get_attribute("srcset").count(" 1440w") == 1
    assert page.locator(".gallery-pair img").first.get_attribute("srcset")
    hero_image.evaluate("img => img.decode()")
    # With width-descriptor srcset, naturalWidth is density-corrected CSS px,
    # not the physical JPEG width; assert actual decode + approved currentSrc.
    assert hero_image.evaluate("img => img.complete && img.naturalWidth > 300")
    assert hero_image.evaluate(
        "img => /\\/media\\/console-overview(?:-(?:960|1440))?\\.jpg$/.test("
        "new URL(img.currentSrc).pathname)")
    # Exactly one image-led, described link per effect.
    cards = page.locator("#effects .fx-gallery-card")
    assert cards.count() == 8
    assert page.locator("#effects .fx-kind").count() == 8
    assert page.locator("#effects .fx-benefit").count() == 8
    assert len(set(cards.evaluate_all("els => els.map(e=>e.href)"))) == 8
    assert page.locator('#effects img[src*="fx-editor-8d-sonku.jpg"]').count() == 1
    gallery = page.locator("#fx-gallery .fx-gallery-card")
    assert gallery.count() == 6
    assert page.locator("#fx-gallery img").count() == 6
    assert page.locator('.fx-explore-bar a[href="./effects/#fx-library"]').is_visible()
    native_hero = page.locator("#fx-native-gallery .fx-gallery-card")
    assert native_hero.count() == 2
    assert page.locator("#fx-native-scenes").count() == 0
    # Only ONE ImmerSIB screenshot is referenced by homepage DOM. Five venue
    # scene images are moved to the dedicated crawlable detail page.
    assert page.locator('img[src*="fx-editor-immersib-"]').count() == 1
    for editor in page.locator("#fx-native-gallery img").all():
        editor.scroll_into_view_if_needed()
        editor.evaluate("img => img.decode()")
        assert editor.evaluate("img => img.complete && img.naturalWidth >= 937")
    assert "DSP OFFLINE" in page.locator("#fx-native-gallery img").last.get_attribute("alt")
    assert "DSP OFFLINE" not in page.locator("#effects").inner_text()
    assert "you may encounter bugs" not in page.locator("#download").inner_text()
    for editor in page.locator("#fx-gallery img").all():
        editor.scroll_into_view_if_needed()
        editor.evaluate("img => img.decode()")
        assert editor.evaluate("img => img.complete && img.naturalWidth > 300")
    assert page.locator("#getting-started .step-grid article").count() == 3
    assert page.locator("#feedback").count() == 1
    assert page.locator('a[href="#effects"]').count() >= 2
    assert page.locator('a[href="./learn/"]').count() >= 1
    assert page.locator('#getting-started a[href="./learn/quick-start/"]').is_visible()
    assert page.locator('.top-nav a[href="./learn/"]').is_visible()
    assert page.locator('.top-nav a[href="./help/"]').is_visible()
    assert page.locator('.journey > a').count() == 4
    assert page.locator('.learn-bridge-path > a').count() == 4
    assert page.locator('.learn-bridge a[href="./id/learn/"]').is_visible()
    assert page.locator('a[href="#feedback"]').count() >= 1
    community = json.loads((ROOT / "content/community.json").read_text("utf-8"))
    if community["origin"] is None:
        assert page.locator('a[href*="issues/new?template=01_bug_report.yml"]').count() == 1
        assert page.locator('a[href*="issues/new?template=02_feature_request.yml"]').count() == 1
    else:
        assert page.locator('a[href*="github.com/masarray/arsonmix/issues"]').count() == 0
        report = community["origin"] + "/new-topic?category_id=" + str(community["categories"]["feedback"]["id"])
        assert page.locator(f'a[href="{report}&jenis=Laporan%20masalah"]').count() == 1
        assert page.locator(f'a[href="{report}&jenis=Usulan%20fitur"]').count() == 1
        snapshot = json.loads((ROOT / "dist-pages/community-topics.json").read_text("utf-8"))
        assert page.locator("#community-topics .community-topic-row").count() == min(3,len(snapshot["topics"]))
        assert page.locator("#community-topics iframe").count() == 0

    assert page.locator("a[href='./preview/']").count() >= 2
    imgs = page.locator(".gallery img,.app-shot img,.brand img,.hero-brand-lockup img")
    assert page.locator(".hero-brand-lockup img").count() == 1
    assert page.locator(".hero-brand-lockup img").evaluate("img=>img.naturalWidth >= 512")
    # Offscreen gallery images also use loading=lazy. Verify the genuine
    # assets after visiting their viewport, without disabling lazy loading.
    for idx in range(imgs.count()):
        img = imgs.nth(idx)
        img.scroll_into_view_if_needed()
        img.evaluate("img => img.decode()")
    assert all(imgs.evaluate_all(
        "nodes=>nodes.map(n=>n.complete && n.naturalWidth>0)")), "Screenshot/brand broken"
    check_reflow(page)
    check_release_navigation(page)


def check_community(browser, site, width, height, label, config):
    # No third-party browsing required: verify actual local entry + all real
    # forum links in the rendered DOM, not a synthetic forum or iframe.
    if config["origin"] is None:
        return
    community = browser.new_page(viewport={"width": width, "height": height}, reduced_motion="reduce")
    community_errors = []
    community.on("pageerror", lambda error: community_errors.append(str(error)))
    origin = config["origin"]
    snapshot = json.loads((ROOT / "dist-pages/community-topics.json").read_text("utf-8"))
    assert community.goto(site + "community/", wait_until="networkidle").status == 200
    for lang, heading in (("en", "Good sound starts"), ("id", "Bikin suara makin bagus")):
        assert community.locator("html").get_attribute("lang") == lang
        assert community.locator("h1").count() == 1
        assert heading in community.locator("h1").inner_text()
        check_inter(community)
        choices = community.locator(".community-choice")
        assert choices.count() == 4
        assert [item.get_attribute("href") for item in choices.all()] == [
            origin + "/c/" + config["categories"][key]["slug"] + "/" + str(config["categories"][key]["id"])
            for key in ("help", "presets", "tutorials", "feedback")]
        assert community.locator(".community-primary").get_attribute("href") == (
            origin + "/new-topic?category_id=" + str(config["categories"]["help"]["id"]))
        assert community.locator(".community-actions .community-secondary").get_attribute("href") == origin + "/search"
        assert community.locator(".community-discussions .community-section-head > a").get_attribute("href") == origin + "/latest"
        assert community.locator(".community-privacy a").get_attribute("href") == (
            origin + "/t/" + config["welcomeTopic"]["slug"] + "/" + str(config["welcomeTopic"]["id"]))
        assert community.locator('link[type="application/rss+xml"]').get_attribute("href") == origin + "/latest.rss"
        assert community.locator(".community-topic-row").count() == len(snapshot["topics"])
        assert community.locator("iframe").count() == 0
        if config["topicsEmbed"] and snapshot["topics"]:
            assert community.locator("script").count() == 1
            assert community.locator("script").get_attribute("src").endswith("/community-live.js")
            details = community.locator("details[data-community-embed]")
            assert details.count() == 1
            assert ("topic_ids=" + ",".join(str(t["id"]) for t in snapshot["topics"])) in details.get_attribute("data-community-embed")
            # Local test server is intentionally not an allowed public embed host.
            # Toggle must keep real direct fallback visible, without a foreign network request.
            details.locator("summary").click()
            assert details.locator(".community-live-panel a").is_visible()
            assert community.locator("iframe").count() == 0
            details.locator("summary").click()
        else:
            assert community.locator("script").count() == 0
        for image in community.locator("img").all():
            assert image.evaluate("el => el.decode().then(()=>el.naturalWidth>0)")
        for test_width in ((320, width) if label == "mobile" else (width,)):
            community.set_viewport_size({"width": test_width, "height": height})
            assert community.evaluate("document.documentElement.scrollWidth - innerWidth") <= 2, (lang, test_width)
            for action in community.locator(".community-choice, .community-primary, .community-actions .community-secondary").all():
                assert action.is_visible()
                assert action.evaluate("el => el.getBoundingClientRect().height >= 40")
            if test_width <= 650:
                assert community.locator(".community-grid").evaluate(
                    "el=>getComputedStyle(el).gridTemplateColumns.trim().split(/ +/).length === 1")
            else:
                assert community.locator(".community-grid").evaluate(
                    "el=>getComputedStyle(el).gridTemplateColumns.trim().split(/ +/).length === 2")
        community.screenshot(path="landing-v1-community-"+lang+"-"+label+".png",full_page=True,animations="disabled")
        if lang == "en":
            community.locator('a[hreflang="id"]').click()
            community.wait_for_url("**/id/community/")
    assert not community_errors, community_errors
    community.close()


def main():
    assert LANDING.is_file(), "Run build_pages.py before landing visual smoke"
    community_config = json.loads((ROOT / "content/community.json").read_text("utf-8"))
    expected_nav = ["#console", "#effects", "./workflows/", "./learn/", "./help/"]
    if community_config["origin"] is not None:
        expected_nav.append("./community/")
    server = ThreadingHTTPServer(("127.0.0.1", 0), QuietSiteHandler)
    worker = Thread(target=server.serve_forever, daemon=True)
    worker.start()
    site = f"http://127.0.0.1:{server.server_port}/"
    try:
        with sync_playwright() as pw:
            browser = pw.chromium.launch(headless=True)
            for width, height, label in ((1440, 900, "desktop"), (390, 844, "mobile")):
                page = browser.new_page(
                    viewport={"width": width, "height": height}, reduced_motion="reduce")
                errors = []
                page.on("pageerror", lambda error: errors.append(str(error)))
                unavailable = {"schemaVersion": 1,
                               "platforms": {"windows": None, "linux": None, "macos": None}}
                page.route(DOWNLOAD_PATTERN, lambda route: route.fulfill(
                    status=200, content_type="application/json", body=json.dumps(unavailable)))
                page.route(LIVE_PATTERN, lambda route: route.fulfill(
                    status=200, content_type="application/json", body="[]"))
                page.goto(site, wait_until="networkidle")
                browser_check(page)
                if label == "desktop":
                    for reflow_width in (320, 360, 768, 960, 1024, 1051, 1180, 1280):
                        page.set_viewport_size({"width": reflow_width, "height": 900})
                        check_reflow(page)
                        assert [link.get_attribute("href") for link in page.locator(".top-nav a").all()] == expected_nav
                        assert all(link.is_visible() for link in page.locator(".top-nav a").all())
                    page.set_viewport_size({"width": width, "height": height})
                assert [link.get_attribute("href") for link in page.locator(".top-nav a").all()] == expected_nav
                check_community(browser, site, width, height, label, community_config)
                for slug, scene_count in (("8d-sonku", 0), ("immersib", 6), ("guitar-fx", 0)):
                    detail = browser.new_page(
                        viewport={"width": width, "height": height},
                        reduced_motion="reduce")
                    response = detail.goto(site + "effects/" + slug + "/", wait_until="networkidle")
                    assert response.status == 200, (slug, response.status)
                    check_inter(detail)
                    assert detail.locator("h1").count() == 1
                    assert detail.locator("link[rel=canonical]").count() == 1
                    assert detail.locator('script[type="application/ld+json"]').count() == 1
                    assert detail.locator(".detail-scene-grid img").count() == scene_count
                    image = detail.locator(".detail-preview img")
                    image.evaluate("img => img.decode()")
                    assert image.evaluate("img => img.naturalWidth > 300")
                    for scene in detail.locator(".detail-scene-grid img").all():
                        scene.scroll_into_view_if_needed()
                        scene.evaluate("img => img.decode()")
                        assert scene.evaluate("img => img.naturalWidth == 937")
                    assert detail.evaluate(
                        "document.documentElement.scrollWidth - innerWidth") <= 2, slug
                    detail.close()
                academy = browser.new_page(viewport={"width":width,"height":height})
                academy_errors = []
                academy.on("pageerror", lambda error: academy_errors.append(str(error)))
                assert academy.goto(site+"learn/").status == 200
                check_inter(academy)
                assert academy.locator(".visual-lesson").count() == 3
                for shot in academy.locator(".visual-lesson img").all():
                    shot.scroll_into_view_if_needed()
                    assert shot.evaluate("el => el.complete && el.naturalWidth > 0") or shot.evaluate("el => el.decode().then(()=>el.naturalWidth>0)")
                assert academy.locator("h1").inner_text() == "ArSonMix Academy"
                academy.locator("#query").fill("microphone")
                academy.wait_for_function("document.querySelectorAll('#search-results li').length > 0")
                assert "results" in academy.locator("#search-status").inner_text()
                academy.locator("#query").fill("zzznomatch")
                academy.wait_for_function("document.querySelector('#search-status').textContent.startsWith('No results')")
                academy.locator("#query").fill("gain")
                academy.wait_for_function("document.querySelectorAll('#search-results li').length > 0")
                assert academy.locator("#search-results a").first.is_visible()
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                academy.locator(".start .primary").click()
                assert academy.url.endswith("/learn/quick-start/")
                assert academy.locator("h1").inner_text() == "Your first mix"
                assert academy.locator(".lesson-nav a[rel=next]").get_attribute("href").endswith("learn/audio-fundamentals/")
                assert academy.locator(".lesson-nav a[rel=prev]").get_attribute("href").endswith("guide/audio-setup/")
                academy.locator(".search-disclosure summary").click()
                academy.locator("#query").fill("output matrix")
                academy.wait_for_function("document.querySelectorAll('#search-results li').length > 0")
                assert academy.locator("#search-results a").first.get_attribute("href").endswith("guide/output-matrix/")
                academy.locator("#query").press("Enter")
                assert academy.locator("#search-results a").first.evaluate("e => e === document.activeElement")
                academy.locator("#query").focus()
                academy.locator("#query").press("Escape")
                assert not academy.locator("#query").is_visible()
                checkpoint = academy.locator(".flow-lab details").first
                assert checkpoint.count() == 1 and not checkpoint.locator("p").is_visible()
                checkpoint.locator("summary").focus()
                checkpoint.locator("summary").press("Enter")
                assert checkpoint.locator("p").is_visible()
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                zoom = academy.locator(".screen-zoom")
                zoom.scroll_into_view_if_needed()
                assert zoom.locator("img").evaluate("el => el.decode().then(()=>el.naturalWidth>0)")
                assert academy.locator(".screen-legend li").count() == 4
                zoom.click()
                assert academy.locator(".academy-viewer").is_visible()
                assert academy.locator(".academy-viewer img").evaluate("el => el.decode().then(()=>el.naturalWidth>0)")
                academy.keyboard.press("Escape")
                assert not academy.locator(".academy-viewer").is_visible()
                assert zoom.evaluate("el => document.activeElement === el")
                academy.locator(".language-link").click()
                assert academy.url.endswith("/id/learn/quick-start/")
                assert academy.locator("html").get_attribute("lang") == "id"
                assert academy.locator("h1").inner_text() == "Mix pertama Anda"
                academy.locator(".search-disclosure summary").click()
                academy.locator("#query").fill("output matrix")
                academy.wait_for_function("document.querySelectorAll('#search-results li').length > 0")
                assert academy.locator("#search-results a").first.get_attribute("href").endswith("id/guide/output-matrix/")
                academy.locator("#query").press("Escape")
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                assert not academy_errors, academy_errors
                academy.screenshot(path="academy-"+label+".png",full_page=True,animations="disabled")
                academy.goto(site+"id/learn/quick-start/")
                video = academy.locator("#visual-walkthrough video")
                assert video.evaluate("""async e => {
                    e.preload='metadata'; e.load();
                    await new Promise((resolve,reject)=>{
                        if(e.readyState>=1)resolve();
                        else {e.addEventListener('loadedmetadata',resolve,{once:true});e.addEventListener('error',reject,{once:true});}
                    });
                    return e.videoWidth===640 && e.videoHeight===360 && Math.abs(e.duration-20)<.1;
                }""")
                assert video.locator('track[default][srclang="id"]').count()==1
                assert academy.locator('#sample-session a[download]').evaluate("""async a=>{
                    const r=await fetch(a.href); const j=await r.json();
                    return r.ok && j.logicalOnly===true && j.master.mute===true && j.outputs.active===0;
                }""")
                for slug in ("compressor","anti-noiz","vocal-delay"):
                    academy.goto(site+"id/guide/fx-"+slug+"/")
                    for audio in academy.locator('audio[src*="native-"]').all():
                        assert audio.evaluate("""async e=>{
                            e.preload='metadata';e.load();
                            await new Promise((resolve,reject)=>{
                                if(e.readyState>=1)resolve();
                                else {e.addEventListener('loadedmetadata',resolve,{once:true});e.addEventListener('error',reject,{once:true});}
                            });
                            return Math.abs(e.duration-3)<.1;
                        }""")
                academy.goto(site+"id/guide/wire-routing/")
                wire_video=academy.locator("#wire-practice-video video")
                assert wire_video.evaluate("""async e=>{
                    e.preload='metadata';e.load();
                    await new Promise((resolve,reject)=>{
                        if(e.readyState>=1)resolve();
                        else {e.addEventListener('loadedmetadata',resolve,{once:true});e.addEventListener('error',reject,{once:true});}
                    });
                    return e.videoWidth===1280 && e.videoHeight===686 && Math.abs(e.duration-18.125)<.2;
                }""")
                assert wire_video.locator('track[default][srclang="id"]').count()==1
                for slug in ("reverb-sis-return","vocal-delay-return"):
                    academy.goto(site+"id/guide/fx-"+slug+"/")
                    assert academy.locator('.screen-zoom img').evaluate("el=>el.decode().then(()=>el.naturalWidth>0)")
                    assert academy.locator('.screen-zoom').get_attribute("href").endswith("academy-editor-"+slug+".jpg")
                academy.goto(site+"learn/")
                assert academy.locator("#practice-media a").count()==6
                assert academy.locator(".path-item").count() == 6
                academy.locator("#path-first-mix summary").click()
                assert academy.locator("#path-first-mix ol li").count() == 6
                assert academy.locator("#path-first-mix ol li").first.is_visible()
                academy.locator("#path-first-mix summary").click()
                for shot in academy.locator(".start-visual img,.visual-lesson img").all():
                    shot.scroll_into_view_if_needed()
                    assert shot.evaluate("el=>el.decode().then(()=>el.naturalWidth>0)")
                academy.evaluate("window.scrollTo(0,0)")
                academy.screenshot(path="academy-home-"+label+".png",full_page=True,animations="disabled")
                academy.goto(site+"learn/#path-routing")
                assert academy.locator("#path-routing").evaluate("e=>e.open")
                assert academy.locator("#path-routing li").count() == 7
                academy.goto(site+"id/workflows/tiktok-live/")
                assert academy.locator(".flow-lab details").count() == 4
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                academy.locator(".flow-lab summary").last.click()
                assert academy.locator(".flow-lab details").last.locator("p").is_visible()
                academy.screenshot(path="academy-workflow-"+label+".png",full_page=True,animations="disabled")
                academy.goto(site+"guide/")
                assert academy.locator(".fx-manual-grid .visual-lesson").count() == 16
                assert academy.locator(".fx-jump a").count() == 6
                assert academy.evaluate("document.querySelector('#mixer-guide').offsetTop < document.querySelector('#fx-library').offsetTop")
                for shot in academy.locator(".fx-manual-grid img").all():
                    shot.scroll_into_view_if_needed()
                    assert shot.evaluate("el => el.decode().then(()=>el.complete && el.naturalWidth>0)")
                academy.locator('.fx-jump a[href="#fx-factory"]').click()
                assert academy.url.endswith("#fx-factory")
                academy.locator('.guide-jump a[href="#fx-library"]').click()
                assert academy.url.endswith("#fx-library")
                assert academy.locator(".conceptual-art").count() == 0
                assert academy.locator(".fx-manual-grid img").count() == 16
                assert academy.locator(".factory-group .visual-lesson").count() == 2
                assert academy.locator('.factory-group a[href$="guide/factory-arson-comp/"]').count() == 1
                assert academy.locator('.factory-group a[href$="guide/factory-arson-verb/"]').count() == 1
                assert academy.locator('.fx-manual-grid a[href$="guide/factory-arson-eq/"]').count() == 0
                assert academy.locator(".fx-library-group").count() == 6
                academy.locator('.fx-manual-grid a[href$="guide/fx-auto-ducker/"]').click()
                assert academy.locator("#control-reference").is_visible()
                assert academy.locator(".signal-diagram").is_visible()
                academy.goto(site+"guide/")
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                for shot in academy.locator(".fx-manual-grid img").all():
                    shot.scroll_into_view_if_needed()
                    assert shot.evaluate("el => el.decode().then(()=>el.complete && el.naturalWidth>0)")
                assert academy.locator(".fx-manual-grid .lesson-art").evaluate_all("els=>new Set(els.map(e=>Math.round(e.getBoundingClientRect().height))).size===1")
                academy.evaluate("window.scrollTo(0,0)")
                academy.screenshot(path="academy-fx-"+label+".png",full_page=True,animations="disabled")
                academy.goto(site+"id/guide/output-matrix/")
                assert academy.locator("h1").inner_text() == "Memahami Output Matrix"
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                academy.goto(site+"workflows/mix-minus/")
                assert academy.locator(".signal-branch").count() == 2
                assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                for lab_route,reading,expected,selector,value,changed in (
                        ("learn/mixing-basics/","out","-15 dBFS","#lab-gain","12","-9 dBFS"),
                        ("guide/fx-compressor/","gr","9 dB","#lab-ratio","2","6 dB"),
                        ("guide/fx-channel-eq/","center","-6 dB","#lab-gain","6","6 dB"),
                        ("guide/fx-anti-noiz/","out","-50 dBFS","#lab-ratio","3","-60 dBFS"),
                        ("guide/fx-auto-ducker/","out","-21 dBFS","#lab-depth","6","-18 dBFS"),
                        ("guide/fx-reverb-sis/","level","-30 dB","#lab-rt","4","-15 dB"),
                        ("guide/fx-vocal-delay/","ms","500 ms","#lab-bpm","60","1000 ms"),
                        ("guide/channels/","left","50 %","#lab-pan","100","0 %"),
                        ("learn/audio-fundamentals/","out","-6 dBFS","#lab-phase","180","-90 dBFS"),
                        ("help/audio-latency/","ms","2.7 ms","#lab-rate","64000","2 ms"),
                        ("guide/sends-on-faders/","post","-36 dBFS","#lab-fader","0","-24 dBFS")):
                    academy.goto(site+lab_route)
                    assert academy.locator(".lab-interactive").is_visible()
                    output = academy.locator('[data-reading="'+reading+'"]')
                    assert output.inner_text() == expected, (lab_route, output.inner_text())
                    initial = academy.locator(".lab-curve").get_attribute("d") + str(academy.locator(".lab-point").get_attribute("cx")) + str(academy.locator(".lab-point").get_attribute("cy"))
                    academy.locator(selector).fill(value)
                    assert output.inner_text() == changed
                    assert academy.locator(".lab-curve").get_attribute("d") + str(academy.locator(".lab-point").get_attribute("cx")) + str(academy.locator(".lab-point").get_attribute("cy")) != initial
                    academy.locator(".lab-reset").click()
                    assert output.inner_text() == expected
                    assert academy.locator("#practice .practice-steps li").count() >= 3
                    assert academy.locator(".practice-download a[download]").count() == 1
                    if lab_route in ("guide/fx-compressor/","guide/fx-anti-noiz/","guide/fx-vocal-delay/"):
                        assert academy.locator("audio[controls][preload=none]").count() == 4
                        assert academy.locator("audio[autoplay]").count() == 0
                    assert academy.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                    assert not academy_errors, academy_errors
                    academy.locator("#learning-lab").scroll_into_view_if_needed()
                    academy.locator("#learning-lab").screenshot(path="academy-lab-"+lab_route.strip("/").split("/")[-1]+"-"+label+".png",animations="disabled")
                academy.close()
                # Both mocked API sources are unavailable; the build-time
                # verified HTML must retain its approved direct asset links.
                seeded = page.locator(".os-card[data-release-tag]").count()
                assert page.locator(".os-card.is-available").count() == seeded
                assert page.locator("a[data-release-link][href]").count() == seeded
                if seeded:
                    assert page.locator("#release-summary").inner_text().startswith("Ready to download")
                else:
                    assert "Downloads are being prepared" in page.locator("#release-summary").inner_text()
                assert not errors, errors
                page.evaluate("window.scrollTo(0,0)")
                check_download_anchor(page)
                page.screenshot(path="landing-hero-" + label + ".png", animations="disabled")
                page.screenshot(path="landing-v1-" + label + ".png",
                                full_page=True, animations="disabled")
                page.close()

            # Progressive enhancement: release links are real verified HTML,
            # not contingent on JavaScript or GitHub's live API availability.
            nojs = browser.new_page(viewport={"width": 1100, "height": 650},
                                    java_script_enabled=False)
            nojs.goto(site)
            check_release_navigation(nojs)
            assert nojs.locator(".app-shot").get_attribute("href") == "./media/console-overview.jpg"
            assert not nojs.locator("#showcase-viewer").is_visible()
            assert nojs.locator('.journey a[href="./workflows/karaoke/"]').is_visible()
            assert nojs.locator('.learn-bridge a[href="./learn/"]').is_visible()
            verified = nojs.locator(".os-card[data-release-tag]").count()
            assert verified == nojs.locator(".os-card.is-available").count()
            # Unhydrated source HTML intentionally has inert #download
            # placeholders. Only exact GitHub asset links count as downloads.
            direct = nojs.locator(
                'a[data-release-link][href^="https://github.com/masarray/arsonmix/releases/download/"]'
            )
            assert verified == direct.count()
            for link in nojs.locator("a[data-release-link]").all():
                if link.get_attribute("href") == "#download":
                    assert link.get_attribute("aria-disabled") == "true"
            assert nojs.locator(".os-state").filter(has_text="NOT PUBLISHED").count() == 0
            nojs.goto(site+"id/")
            assert nojs.locator("html").get_attribute("lang") == "id"
            assert nojs.locator(".os-card[data-release-tag]").count() == verified
            assert nojs.locator('a[data-release-link][href^="https://github.com/masarray/arsonmix/releases/download/"]').count() == verified
            assert nojs.locator('a[href="./effects/"]').count() >= 1
            nojs.goto(site+"id/effects/compressor/")
            assert nojs.locator("html").get_attribute("lang") == "id"
            assert nojs.locator(".detail-preview img").count() == 1
            for prefix in ("","id/"):
                nojs.goto(site+prefix+"learn/quick-start/")
                assert nojs.locator('#visual-walkthrough video[controls][preload="none"]').count()==1
                assert nojs.locator('#visual-walkthrough video track[kind="captions"]').count()==2
                assert nojs.locator('#sample-session a[download][href$="first-mix.smix"]').count()==1
                nojs.goto(site+prefix+"guide/fx-compressor/")
                assert nojs.locator('#sample-session a[download][href$="vocal-compressor.smix"]').count()==1
                assert nojs.locator('audio[controls][preload=none]').count()==4
            nojs.goto(site+"guide/fx-compressor/")
            assert nojs.locator(".lab-example").is_visible()
            assert not nojs.locator(".lab-interactive").is_visible()
            assert nojs.locator("#practice").is_visible()
            nojs.goto(site+"learn/")
            nojs.locator("#path-first-mix summary").click()
            assert nojs.locator("#path-first-mix ol li").first.is_visible()
            nojs.locator("#path-first-mix ol li").first.locator("a").click()
            assert nojs.url.endswith("/guide/installation/")
            assert nojs.locator(".lesson-nav a[rel=next]").is_visible()
            nojs.goto(site+"learn/quick-start/")
            nojs.locator(".search-disclosure summary").click()
            assert nojs.locator(".search noscript a").is_visible()
            assert nojs.locator(".screen-zoom").get_attribute("href").endswith("media/console-overview.jpg")
            nojs.locator(".flow-lab summary").first.click()
            assert nojs.locator(".flow-lab details").first.locator("p").is_visible()
            assert nojs.locator("h1").inner_text() == "Your first mix"
            assert nojs.locator("article section").count() >= 3
            assert nojs.locator(".related a").count() >= 3
            nojs.close()

            def entry(suffix):
                name = "ArSonMix-v0.9.0-" + suffix
                return {"tag": "v0.9.0", "name": name, "url": OFFICIAL + name,
                        "size": 65000000, "sha256": "a" * 64, "prerelease": True,
                        "publishedAt": "2026-11-08T00:00:00Z"}

            valid = {"schemaVersion": 1, "appDownloads": 17137, "platforms": {
                "windows": entry("Windows-x64-Setup.exe"),
                "linux": entry("Linux-x86_64.AppImage"),
                "macos": entry("macOS-universal.dmg")}}
            page = browser.new_page(viewport={"width": 1366, "height": 768}, reduced_motion="no-preference")
            page.add_init_script("""window.downloadReelAnimations = 0;
                const animate = Element.prototype.animate;
                Element.prototype.animate = function(...args) {
                    if (this.classList.contains("download-reel-strip")) window.downloadReelAnimations++;
                    return animate.apply(this, args);
                };""")
            page.route(DOWNLOAD_PATTERN, lambda route: route.fulfill(
                status=200, content_type="application/json", body=json.dumps(valid)))
            page.route(LIVE_PATTERN, lambda route: route.fulfill(
                status=200, content_type="application/json", body="[]"))
            page.goto(site)
            held = page.locator("body").get_attribute("data-windows-security-hold") == "true"
            page.wait_for_function(
                "document.querySelectorAll('.os-card.is-available').length === " + ("2" if held else "3"))
            browser_check(page)
            dates = page.locator(".os-card.is-available [data-release-date]")
            assert dates.all_inner_texts() == ["Released 8 Nov 2026 · 00:00 UTC"] * (2 if held else 3)
            counter = page.locator("#download-stat")
            counter.scroll_into_view_if_needed()
            page.wait_for_function("document.querySelectorAll('#download-stat .download-reel').length === 5")
            page.wait_for_function("window.downloadReelAnimations > 0")
            page.wait_for_function("""Array.from(document.querySelectorAll('#download-stat .download-reel-strip'))
                .every(strip => strip.childElementCount === 1)""")
            assert counter.locator(".download-reels").get_attribute("aria-hidden") == "true"
            assert counter.locator(".download-reels").text_content() == "17,137"
            assert counter.is_visible()
            assert counter.locator("strong").evaluate("el => el.firstElementChild?.textContent ?? el.textContent") == "17,137"
            assert counter.locator(":scope > span").inner_text() == "downloaded"
            assert counter.locator("strong").evaluate("el => getComputedStyle(el).backgroundImage !== 'none'")
            assert counter.locator(".download-reel").last.evaluate("el => getComputedStyle(el).color !== getComputedStyle(el.closest('strong')).color")
            windows = page.locator("[data-platform=windows] [data-release-link]")
            if held:
                assert windows.get_attribute("href") is None
                assert windows.get_attribute("aria-disabled") == "true"
            else:
                assert windows.get_attribute("href") == OFFICIAL + "ArSonMix-v0.9.0-Windows-x64-Setup.exe"
            assert windows.get_attribute("target") is None, "Downloads must not open GitHub tabs"
            for os in ("linux", "macos"):
                assert page.locator("[data-platform=" + os + "] [data-release-link]").get_attribute(
                    "href").startswith(OFFICIAL)
            assert page.locator("#release-summary").inner_text().startswith(
                "Ready to download")
            page.close()
            # Keep the approved reel design intact as downloads gain digits.
            for lang, separator in (("en", ","), ("id", ".")):
                for motion in ("reduce", "no-preference"):
                    narrow = browser.new_page(viewport={"width": 320, "height": 700}, reduced_motion=motion, locale=lang)
                    narrow.route(LIVE_PATTERN, lambda route: route.fulfill(json=[]))
                    for total in (999999, 1000000, 9999999, 99999999):
                        narrow.route(DOWNLOAD_PATTERN, lambda route: route.fulfill(json={**valid, "appDownloads": total}), times=1)
                        narrow.goto(site + ("?lang=en" if lang == "en" else "id/"))
                        narrow_counter = narrow.locator("#download-stat")
                        narrow_counter.scroll_into_view_if_needed()
                        formatted = f"{total:,}".replace(",", separator)
                        narrow.wait_for_function("""expected => {
                            const reel = document.querySelector('#download-stat .download-reels');
                            return reel?.textContent === expected &&
                                Array.from(reel.querySelectorAll('.download-reel-strip')).every(strip => strip.childElementCount === 1);
                        }""", arg=formatted)
                        assert narrow_counter.evaluate("""el => {
                            const counter = el.getBoundingClientRect(), reels = el.querySelector('.download-reels');
                            const display = reels.getBoundingClientRect();
                            return counter.left >= 0 && counter.right <= innerWidth + 1 &&
                                display.left >= counter.left - 1 && display.right <= counter.right + 1 &&
                                reels.scrollWidth <= reels.clientWidth + 1;
                        }"""), (lang, motion, total)
                    narrow.close()
            for viewport in ({"width": 1366, "height": 768}, {"width": 390, "height": 844}):
                localized = browser.new_page(viewport=viewport, locale="id-ID", timezone_id="Asia/Jakarta", reduced_motion="reduce")
                localized.route(DOWNLOAD_PATTERN, lambda route: route.fulfill(status=200, content_type="application/json", body=json.dumps(valid)))
                localized.route(LIVE_PATTERN, lambda route: route.fulfill(status=200, content_type="application/json", body="[]"))
                localized.goto(site)
                localized.wait_for_url("**/id/")
                assert localized.locator("html").get_attribute("lang") == "id"
                editions_id = localized.locator(".download-intro").inner_text()
                assert "Linux dan macOS tersedia sebagai versi uji mixer native" in editions_id
                assert "Browser bawaan dan beberapa fitur Windows belum tersedia" in editions_id
                assert "Dipindai dengan Microsoft Defender aktif; tidak ada deteksi dalam pengujian rilis" in editions_id
                assert "Pemberitahuan untuk pengguna Beta.10 atau Beta.11" not in localized.locator("body").inner_text()
                assert localized.get_by_role("heading", name="Karaoke dengan YouTube (Windows)", exact=True).is_visible()
                localized.wait_for_function("document.querySelectorAll('.os-card.is-available').length === " + ("2" if held else "3"))
                if held:
                    assert localized.locator("[data-platform=windows] [data-release-link]").get_attribute("href") is None
                assert localized.locator("#release-summary").inner_text().startswith("Siap diunduh")
                dates = localized.locator(".os-card.is-available [data-release-date]")
                assert dates.all_inner_texts() == ["Rilis 8 Nov 2026 · 07:00 WIB"] * (2 if held else 3)
                assert dates.evaluate_all("els => els.every(e => e.scrollWidth <= e.clientWidth + 1 && e.dateTime === '2026-11-08T00:00:00Z')")
                counter = localized.locator("#download-stat")
                assert counter.is_visible()
                assert counter.locator("strong").evaluate("el => el.firstElementChild?.textContent ?? el.textContent") == "17.137"
                assert counter.locator(":scope > span").inner_text() == "kali diunduh"
                bounds = counter.bounding_box()
                assert bounds["x"] >= 0 and bounds["x"] + bounds["width"] <= viewport["width"]
                assert counter.evaluate("el => el.scrollWidth <= el.clientWidth + 2")
                assert localized.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                check_download_anchor(localized)
                counter.scroll_into_view_if_needed()
                localized.wait_for_function("document.querySelectorAll('#download-stat .download-reel').length === 5")
                assert counter.locator(".download-reel-face").count() == 5
                assert counter.locator(".download-reels").text_content() == "17.137"
                localized.screenshot(path="landing-id-"+str(viewport["width"])+".png",full_page=True,animations="disabled")
                localized.locator(".locale-switch").click()
                localized.wait_for_url("**/?lang=en")
                localized.goto(site)
                assert localized.locator("html").get_attribute("lang") == "en"
                localized.goto(site+"id/effects/")
                assert localized.locator(".fx-manual-grid .visual-lesson").count() == 16
                assert localized.locator('.fx-manual-grid a[href$="guide/factory-arson-eq/"]').count() == 0
                assert localized.locator(".factory-group .visual-lesson").count() == 2
                localized.goto(site+"id/effects/immersib/")
                assert localized.locator(".detail-preview img").evaluate("e=>e.decode().then(()=>e.naturalWidth>0)")
                assert localized.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                localized.close()
            for width, language in ((390, "id/"), (1366, "")):
                tutorial = browser.new_page(viewport={"width": width, "height": 844})
                tutorial.route("https://i.ytimg.com/**", lambda route: route.abort())
                tutorial.route("https://www.youtube-nocookie.com/**", lambda route: route.abort())
                tutorial.goto(site + language + "tutorials/")
                assert tutorial.locator(".tutorial-card").count() == 5
                assert tutorial.locator("iframe").count() == 0
                assert tutorial.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                tutorial.locator("#android .tutorial-card a").click()
                tutorial.wait_for_url("**/tutorials/android/")
                assert tutorial.locator("iframe").get_attribute("src").endswith("/zYfYlYO4DBg")
                assert tutorial.locator(".tutorial-watch").is_visible()
                assert tutorial.evaluate("document.documentElement.scrollWidth-innerWidth") <= 2
                tutorial.close()
            browser.close()
    finally:
        server.shutdown()
        server.server_close()
        worker.join(timeout=5)
    print("PASS landing: HTTP same-origin, desktop/mobile, OS availability, catalog-only download CTAs and official release information")


if __name__ == "__main__":
    main()
