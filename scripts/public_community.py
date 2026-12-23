"""Optional, HTML-first Discourse community integration (not a second forum backend).

A blank origin deliberately publishes nothing: only a verified owner-created,
public Discourse instance may activate links or an optional topic-list embed.
"""
from html import escape
import json
from pathlib import Path
import re
import shutil
from urllib.parse import urlsplit

ROOT = Path(__file__).resolve().parents[1]
CONFIG = ROOT / "content/community.json"
ROUTES = ("community/", "id/community/")
# One canonical set of four beginner-readable forum categories. The numeric
# IDs are admitted only after the owner-created Discourse categories exist.
CATEGORIES = {
    "help": ("Ask & get help", "Tanya dan minta bantuan",
             "No sound? Need help setting up?", "Suara belum keluar? Bingung setting?",
             "M21 11.5a8.4 8.4 0 0 1-.9 3.8 8.5 8.5 0 0 1-7.6 4.7 8.4 8.4 0 0 1-3.8-.9L3 21l1.9-5.7a8.4 8.4 0 0 1-.9-3.8 8.5 8.5 0 0 1 4.7-7.6 8.4 8.4 0 0 1 3.8-.9h.5a8.5 8.5 0 0 1 8 8z"),
    "presets": ("Share presets", "Berbagi preset",
                "Find and share your favorite sounds.", "Cari dan bagikan setelan suara favorit.",
                "M4 7h16M4 17h16M8 4v6M16 14v6M4 12h16M12 9v6"),
    "tutorials": ("Learn together", "Belajar bareng",
                  "Tips for karaoke, recording and streaming.", "Tips karaoke, rekaman, dan siaran.",
                  "M4 5h16v14H4zM10 9l5 3-5 3z"),
    "feedback": ("Ideas & bug reports", "Saran dan laporan bug",
                 "Help make the mixer better.", "Bantu ArSonMix jadi lebih baik.",
                 "M12 2v2M12 20v2M4.9 4.9l1.4 1.4m11.4 11.4 1.4 1.4M2 12h2m16 0h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4M9 18h6m-6-3a5 5 0 1 1 6 0l-.5 1H9.5z"),
}


def load_community(source=CONFIG):
    data = json.loads(Path(source).read_text(encoding="utf-8"))
    return validate_community(data)


def validate_community(data):
    if (not isinstance(data, dict) or set(data) != {"origin", "categories", "topicsEmbed", "welcomeTopic"}
            or type(data["topicsEmbed"]) is not bool or not isinstance(data["categories"], dict)):
        raise ValueError("Invalid community configuration")
    origin = data["origin"]
    if origin is None:
        if data["categories"] or data["topicsEmbed"] or data["welcomeTopic"] is not None:
            raise ValueError("Unconfigured community cannot expose links or embed")
        return None
    if not isinstance(origin, str):
        raise ValueError("Community origin must be a verified public HTTPS forum")
    parsed = urlsplit(origin)
    # Free plan's verified Discourse-managed origin; avoid arbitrary third-party
    # hosts, credentials, paths, ports, redirects or origin injection.
    if (not re.fullmatch(r"https://[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?\.discourse\.group", origin)
            or parsed.scheme != "https" or parsed.netloc != parsed.hostname):
        raise ValueError("Community origin must be an exact discourse.group HTTPS origin")
    categories = data["categories"]
    if set(categories) != set(CATEGORIES) or any(
            not isinstance(v, dict) or set(v) != {"slug", "id"} or
            not isinstance(v["slug"], str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,79}", v["slug"]) or
            type(v["id"]) is not int or not 0 < v["id"] <= 2147483647
            for v in categories.values()):
        raise ValueError("All four verified public category slug/ID pairs are required")
    if len({v["id"] for v in categories.values()}) != len(CATEGORIES):
        raise ValueError("Community category IDs must be distinct")
    welcome = data["welcomeTopic"]
    if (not isinstance(welcome, dict) or set(welcome) != {"slug", "id"} or
            not isinstance(welcome["slug"], str) or not re.fullmatch(r"[a-z0-9][a-z0-9-]{0,99}", welcome["slug"]) or
            type(welcome["id"]) is not int or not 0 < welcome["id"] <= 2147483647):
        raise ValueError("Verified public welcome topic slug/ID is required")
    return data


def community_routes():
    return ROUTES if load_community() else ()


def decorate_home(html):
    """Insert only after activation, before the existing locale generator."""
    if not load_community():
        return html
    replacements = (
        ('<link rel="stylesheet" href="./landing.css">',
         '<link rel="stylesheet" href="./landing.css">\n  <link rel="stylesheet" href="./community.css">'),
        ('<nav class="top-nav" aria-label="Main navigation">',
         '<nav class="top-nav community-enabled-nav" aria-label="Main navigation">'),
        ('<a href="./help/">Help</a>', '<a href="./help/">Help</a><a href="./community/">Community</a>'),
        ('<div class="feedback-actions">', '<div class="feedback-actions">\n        <a href="./community/" class="btn btn-primary">Join the community <span aria-hidden="true">→</span></a>'),
        ('class="btn btn-primary">Get help / report a problem', 'class="btn btn-outline">Get help / report a problem'),
    )
    for old, new in replacements:
        if old not in html:
            raise ValueError("Community landing anchor changed: " + old)
        html = html.replace(old, new)
    return html


def document(public_url, lang, config):
    id_lang = lang == "id"
    def tr(en, ind): return ind if id_lang else en
    root = "../../" if id_lang else "../"
    home = "../"
    route = "id/community/" if id_lang else "community/"
    title = tr("ArSonMix Community", "Komunitas ArSonMix")
    description = tr("Ask questions, share presets and learn to mix with fellow ArSonMix users.",
                     "Tanya, berbagi preset, dan belajar mixing bersama pengguna ArSonMix.")
    live = config is not None
    origin = config["origin"] if live else ""
    def icon(path):
        return '<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="' + path + '"/></svg>'
    cards = []
    for key, (en, ind, detail, detail_id, path) in CATEGORIES.items():
        name, caption = tr(en, ind), tr(detail, detail_id)
        # Discourse canonical category route requires verified slug and ID.
        category = config["categories"][key] if live else None
        href = origin + "/c/" + category["slug"] + "/" + str(category["id"]) if live else ""
        body = f'{icon(path)}<div><h2>{escape(name)}</h2><p>{escape(caption)}</p></div>'
        cards.append(f'<a class="community-choice" href="{href}">{body}<span aria-hidden="true">→</span></a>' if live
                     else f'<article class="community-choice">{body}</article>')
    actions = (f'<a class="community-primary" href="{origin}/new-topic?category_id={config["categories"]["help"]["id"]}">{tr("Ask a question","Tanya komunitas")} →</a>'
               f'<a class="community-secondary" href="{origin}/search">{tr("Search discussions","Cari jawaban")}</a>') if live else '<p class="community-status">'+tr("Community setup in progress. No forum is connected yet.","Komunitas sedang disiapkan. Forum belum terhubung.")+'</p>'
    discussions = ""
    if live:
        latest = f'<a class="community-secondary" href="{origin}/latest">{tr("Open all discussions","Buka semua diskusi")} →</a>'
        if config["topicsEmbed"]:
            # Official Discourse EmbedController#topics, same endpoint used by
            # embed-topics.js; no third-party JS executing in our page.
            # Use the basic read-only template without account tokens.
            frame = f'<iframe title="{tr("Latest public forum discussions","Diskusi publik terbaru")}" src="{origin}/embed/topics?per_page=6&amp;template=basic" loading="lazy" referrerpolicy="origin" sandbox="allow-top-navigation-by-user-activation"></iframe>'
            note = tr("If the list does not appear, open all discussions.", "Kalau daftar tidak muncul, buka semua diskusi.")
        else:
            frame = ""
            note = tr("Read recent questions and join the discussion directly in the forum.", "Baca pertanyaan terbaru dan ikut ngobrol langsung di forum.")
        discussions = f'<section class="community-discussions" aria-labelledby="latest"><div class="community-section-head"><div><h2 id="latest">{tr("Latest discussions","Diskusi terbaru")}</h2><p>{note}</p></div>{latest}</div>{frame}</section>'
    welcome_link = (f' <a href="{origin}/t/{config["welcomeTopic"]["slug"]}/{config["welcomeTopic"]["id"]}">{tr("Community guide","Panduan komunitas")} →</a>' if live else "")
    rss = (f'<link rel="alternate" type="application/rss+xml" title="{title}" href="{origin}/latest.rss">' if live else "")
    robots = "" if live else '<meta name="robots" content="noindex,nofollow">'
    frame_policy = origin if live and config["topicsEmbed"] else "'none'"
    csp = f"default-src 'none'; style-src 'self'; font-src 'self'; img-src 'self'; frame-src {frame_policy}; base-uri 'none'; form-action 'none'; object-src 'none'"
    canonical = public_url + route
    return f"""<!doctype html>
<html lang="{lang}">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="dark"><meta name="theme-color" content="#0c0d10">
<meta http-equiv="Content-Security-Policy" content="{csp}">
{robots}<title>{title}</title><meta name="description" content="{description}">
<link rel="canonical" href="{escape(canonical)}">
<link rel="alternate" hreflang="en" href="{escape(public_url)}community/">
<link rel="alternate" hreflang="id" href="{escape(public_url)}id/community/">
<link rel="alternate" hreflang="x-default" href="{escape(public_url)}community/">
{rss}<meta property="og:type" content="website"><meta property="og:title" content="{title}">
<meta property="og:description" content="{description}"><meta property="og:url" content="{escape(canonical)}">
<link rel="icon" href="{root}favicon.ico"><link rel="stylesheet" href="{root}site-design.css"><link rel="stylesheet" href="{root}community.css">
</head>
<body class="community-page">
<a class="community-skip" href="#content">{tr("Skip to content","Lewati ke konten")}</a>
<header class="community-header"><div class="community-shell community-bar">
<a class="community-brand" href="{home}"><img src="{root}arsonmix-128.png" width="34" height="34" alt="">ArSonMix</a>
<nav aria-label="{tr("Main navigation","Navigasi utama")}"><a href="{home}help/">{tr("Help","Bantuan")}</a><a href="{home}tutorials/">{tr("Tutorials","Tutorial")}</a><a href="{root}{tr("id/community/","community/")}" hreflang="{tr("id","en")}">{tr("ID","EN")}</a><a class="community-download" href="{home}#download">{tr("Download","Unduh")}</a></nav>
</div></header>
<main id="content" class="community-shell">
<section class="community-hero"><div class="community-hero-copy">
<p class="community-kicker"><span aria-hidden="true"></span>{title}</p>
<h1>{tr("Good sound starts","Bikin suara makin bagus")}<br><em>{tr("with good company.","bareng komunitas.")}</em></h1>
<p>{description}</p><div class="community-actions">{actions}</div>
</div><img class="community-mascot" src="{root}media/audio-assistant.png" alt="" width="160" height="160" decoding="async"></section>
<section class="community-categories" aria-labelledby="categories"><h2 id="categories">{tr("What can we help you with?","Mau ngobrol soal apa?")}</h2><div class="community-grid">{"".join(cards)}</div></section>
{discussions}
<section class="community-help"><div><h2>{tr("Just getting started?","Baru pertama kali pakai mixer?")}</h2><p>{tr("Follow the quick guide or watch a tutorial first.","Ikuti panduan singkat atau tonton video tutorial dulu.")}</p></div><a class="community-secondary" href="{home}learn/quick-start/">{tr("Quick start","Cara mulai")} →</a></section>
<p class="community-privacy">{tr("Keep passwords, remote-help codes and private information out of public posts.","Jangan bagikan kata sandi, kode bantuan jarak jauh, atau info pribadi di postingan publik.")}{welcome_link}</p>
</main>
<footer class="community-shell community-footer"><a href="{home}">ArSonMix</a><a href="{home}help/">{tr("Help","Bantuan")}</a></footer>
</body>
</html>"""


def build_community(destination, public_url):
    root = Path(destination)
    config = load_community()
    if config is None:
        # A reused output directory cannot retain a previously enabled page.
        for route in ROUTES:
            (root / route / "index.html").unlink(missing_ok=True)
        (root / "community.css").unlink(missing_ok=True)
        return
    shutil.copyfile(ROOT / "site/community.css", root / "community.css")
    for route in ROUTES:
        target = root / route / "index.html"
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(document(public_url, "id" if route.startswith("id/") else "en", config), encoding="utf-8")
    home = root / "index.html"
    home.write_text(decorate_home(home.read_text(encoding="utf-8")), encoding="utf-8")
