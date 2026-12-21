"""Generate a lightweight bilingual tutorial library and its Android watch page."""
from html import escape
import json
from pathlib import Path
import re
import shutil

ANDROID_PROJECT = "https://github.com/masarray/arsonplay#android-field"
CHANNEL = "https://www.youtube.com/@sonkupik"
YOUTUBE = "https://www.youtube.com/watch?v="
PLAYER = "https://www.youtube-nocookie.com/embed/"

# Curated from the official SonKuPik channel. Text describes the videos, not
# additional capabilities asserted to exist in a published package.
DESKTOP = (
    ("mFzR9xBzuao", "11:30", "Connect a sound card", "Sambungkan sound card",
     "Meet the mixer, see the controls and learn how a sound card fits into the setup.",
     "Kenali mixer, lihat kontrolnya, dan pahami cara menyambungkan sound card."),
    ("Uz_jKB67tCY", "26:26", "Live karaoke with Maono PS22", "Live karaoke dengan Maono PS22",
     "Follow Mas Ari through input and output routing for a live karaoke mix.",
     "Ikuti Mas Ari mengatur jalur input dan output untuk karaoke live."),
    ("cQmeTpnAkmo", "8:30", "Play YouTube through ArSonMix", "Setel YouTube di ArSonMix",
     "See how the built-in browser fits into an ArSonMix session.",
     "Lihat cara menggunakan browser bawaan saat mixing dengan ArSonMix."),
    ("tZAgo_QxOa0", "12:17", "Tour the ArSonMix update", "Lihat pembaruan ArSonMix",
     "A guided tour of the mixer and effects. The video shows an earlier build.",
     "Tur mixer dan efek bawaan. Video ini menampilkan versi sebelumnya."),
)
ANDROID = (
    "zYfYlYO4DBg", "6:43", "ArSonPlay: digital mixing on Android",
    "ArSonPlay: mixer digital di HP Android",
    "Mas Ari introduces ArSonPlay, the Android mixer inspired by ArSonMix, and shows how to get started.",
    "Mas Ari memperkenalkan ArSonPlay, mixer Android yang terinspirasi ArSonMix, dan menunjukkan cara memulainya.",
)


def video_routes():
    return ("tutorials/", "tutorials/android/", "id/tutorials/", "id/tutorials/android/")


def thumb(video_id):
    if not re.fullmatch(r"[A-Za-z0-9_-]{11}", video_id):
        raise ValueError("Invalid curated YouTube ID")
    return "https://i.ytimg.com/vi/" + video_id + "/mqdefault.jpg"


def card(video, id_lang, *, featured=False):
    video_id, duration, title, title_id, detail, detail_id = video
    heading, description = (title_id, detail_id) if id_lang else (title, detail)
    label = "Tonton tutorial" if id_lang else "Watch tutorial"
    url = "./android/" if featured else YOUTUBE + video_id
    rel = "" if featured else ' rel="noopener noreferrer"'
    return f"""<article class="tutorial-card">
      <a href="{url}"{rel} aria-label="{escape(label + ': ' + heading)}">
        <div class="tutorial-image"><img src="{thumb(video_id)}" width="320" height="180" alt="" loading="lazy" decoding="async" referrerpolicy="no-referrer">
          <span class="tutorial-play" aria-hidden="true">▶</span><span class="tutorial-duration">{duration}</span>
        </div>
        <div class="tutorial-card-copy"><h3>{escape(heading)}</h3><p>{escape(description)}</p><strong>{label} <span aria-hidden="true">→</span></strong></div>
      </a>
    </article>"""


def document(public_url, lang, *, watch=False):
    id_lang = lang == "id"
    prefix = "id/" if id_lang else ""
    suffix = "tutorials/android/" if watch else "tutorials/"
    route = prefix + suffix
    root = "../" * route.count("/")
    home = root + prefix
    canonical = public_url + route
    switch = root + ("" if id_lang else "id/") + suffix
    tr = lambda en, id_text: id_text if id_lang else en
    download = tr("Download", "Unduh")
    library = tr("Video tutorials", "Video tutorial")
    guide = tr("Written guides", "Panduan tertulis")
    android_project = tr("Android project and FIELD instructions", "Proyek Android dan petunjuk FIELD")
    skip = tr("Skip to content", "Lewati ke konten")
    if watch:
        vid, duration, name, name_id, info, info_id = ANDROID
        name, info = (name_id, info_id) if id_lang else (name, info)
        embed = PLAYER + vid
        image = thumb(vid)
        title = name
        description = info
        schema = {
            "@context": "https://schema.org", "@type": "VideoObject",
            "name": name, "description": info, "thumbnailUrl": image,
            "uploadDate": "2026-12-13", "duration": "PT6M43S",
            "embedUrl": embed, "mainEntityOfPage": canonical,
            "author": {"@type": "Person", "name": "Mas Ari", "url": CHANNEL},
        }
        ld = '<script type="application/ld+json">' + json.dumps(
            schema, ensure_ascii=False).replace("<", "\\u003c") + "</script>"
        steps = tr(
            ("Install an official FIELD test build on Android 9 or newer.",
             "Start at low volume. For mic monitoring, connect wired headphones or a compatible USB interface.",
             "Select input and output in I/O, then check the meters before raising MAIN."),
            ("Pasang build uji FIELD resmi di Android 9 atau yang lebih baru.",
             "Mulai dengan volume rendah. Untuk memantau suara mikrofon, sambungkan headphone kabel atau perangkat audio USB yang kompatibel.",
             "Pilih input dan output di I/O, lalu periksa meter sebelum menaikkan MAIN."))
        items = "".join("<li>" + escape(step) + "</li>" for step in steps)
        body = f"""
<section class="tutorial-hero">
  <a class="tutorial-back" href="../">← {library}</a>
  <p class="tutorial-kicker">ARSONPLAY / ANDROID · {duration}</p>
  <h1>{escape(title)}</h1><p>{escape(description)}</p>
</section>
<figure class="tutorial-watch">
  <iframe src="{embed}" title="{escape(title)}" loading="lazy" width="960" height="540"
    allow="encrypted-media; picture-in-picture; fullscreen" allowfullscreen referrerpolicy="strict-origin-when-cross-origin"></iframe>
  <figcaption><a href="{YOUTUBE + vid}" rel="noopener noreferrer">{tr("Open on YouTube", "Buka di YouTube")} ↗</a> · SonKuPik (Mas Ari)</figcaption>
</figure>
<section class="tutorial-start" aria-labelledby="android-start">
  <h2 id="android-start">{tr("Before your first mix", "Sebelum mulai mixing")}</h2>
  <ol>{items}</ol>
  <p>{tr("ArSonPlay is a separate Android test build. The phone’s web player can use Android’s own audio route; Windows ASIO and desktop VST3 instructions do not apply.",
          "ArSonPlay adalah build uji Android terpisah. Pemutar web bisa memakai jalur audio Android sendiri; petunjuk ASIO Windows dan VST3 desktop tidak berlaku.")}</p>
  <a class="tutorial-cta" href="{ANDROID_PROJECT}">{android_project} ↗</a>
</section>"""
    else:
        title = tr("ArSonMix and ArSonPlay video tutorials", "Tutorial video ArSonMix dan ArSonPlay")
        description = tr("Learn ArSonMix on desktop and ArSonPlay on Android with videos from Mas Ari. Start with setup, then try karaoke, routing and the built-in browser.",
                         "Belajar ArSonMix di komputer dan ArSonPlay di HP Android lewat video Mas Ari. Mulai dari pemasangan, lalu coba karaoke, routing dan browser bawaan.")
        image = public_url + "media/console-overview.jpg"
        ld = ""
        desktop_cards = "\n".join(card(video, id_lang) for video in DESKTOP)
        mobile_card = card(ANDROID, id_lang, featured=True)
        body = f"""
<section class="tutorial-hero">
  <p class="tutorial-kicker">{tr("LEARN WITH MAS ARI", "BELAJAR BARENG MAS ARI")}</p>
  <h1>{escape(title)}</h1><p>{escape(description)}</p>
  <nav class="tutorial-jump" aria-label="{tr("Tutorial platform", "Platform tutorial")}">
    <a href="#desktop">{tr("ArSonMix desktop", "ArSonMix komputer")}</a><a href="#android">ArSonPlay Android</a>
  </nav>
</section>
<section id="desktop" class="tutorial-section" aria-labelledby="desktop-title">
  <h2 id="desktop-title">{tr("ArSonMix desktop", "ArSonMix komputer")}</h2>
  <p>{tr("These demos use Windows. Linux and macOS preview packages may look different and do not have Windows ASIO.",
          "Demo ini menggunakan Windows. Tampilan paket pratinjau Linux dan macOS bisa berbeda dan tidak memakai ASIO Windows.")}</p>
  <div class="tutorial-grid">{desktop_cards}</div>
</section>
<section id="android" class="tutorial-section tutorial-mobile" aria-labelledby="android-title">
  <div><p class="tutorial-kicker">ANDROID 9+ / FIELD</p><h2 id="android-title">ArSonPlay Android</h2>
    <p>{tr("See the touch mixer on a phone, then follow the official Android setup instructions.",
            "Lihat mixer layar sentuh di HP, lalu ikuti petunjuk pemasangan Android dari proyek resminya.")}</p>
    <a class="tutorial-cta" href="{ANDROID_PROJECT}">{android_project} ↗</a>
  </div>
  {mobile_card}
</section>"""
    return f"""<!doctype html>
<html lang="{lang}">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="color-scheme" content="dark"><meta name="theme-color" content="#0c0d10">
<title>{escape(title)} | ArSonMix</title><meta name="description" content="{escape(description)}">
<link rel="canonical" href="{escape(canonical)}">
<link rel="alternate" hreflang="en" href="{escape(public_url + suffix)}">
<link rel="alternate" hreflang="id" href="{escape(public_url + 'id/' + suffix)}">
<link rel="alternate" hreflang="x-default" href="{escape(public_url + suffix)}">
<meta property="og:type" content="{ 'video.other' if watch else 'website' }">
<meta property="og:title" content="{escape(title)}"><meta property="og:description" content="{escape(description)}">
<meta property="og:url" content="{escape(canonical)}"><meta property="og:image" content="{escape(image)}">
<link rel="icon" href="{root}favicon.ico">
<link rel="stylesheet" href="{root}site-design.css"><link rel="stylesheet" href="{root}tutorials.css">
{ld}
</head>
<body class="tutorials">
<a class="tutorial-skip" href="#content">{skip}</a>
<header class="tutorial-header"><div class="tutorial-shell">
  <a class="tutorial-brand" href="{home}"><img src="{root}arsonmix-128.png" width="32" height="32" alt="">ArSonMix</a>
  <nav aria-label="{tr("Main navigation", "Navigasi utama")}">
    <a href="{home}learn/">{guide}</a><a href="{switch}" hreflang="{tr("id", "en")}">{tr("Indonesia", "English")}</a>
    <a class="tutorial-cta" href="{home}#download">{download} ↓</a>
  </nav>
</div></header>
<main id="content" class="tutorial-shell">{body}</main>
<footer class="tutorial-footer"><div class="tutorial-shell">
  <a href="{home}">ArSonMix</a><a href="{CHANNEL}" rel="noopener noreferrer">YouTube SonKuPik ↗</a><a href="{home}#download">{download} ArSonMix</a>
</div></footer>
</body>
</html>
"""


def build_video_pages(destination, public_url):
    root = Path(destination)
    source = Path(__file__).resolve().parents[1] / "site" / "tutorials.css"
    shutil.copyfile(source, root / "tutorials.css")
    for route in video_routes():
        target = root / route / "index.html"
        target.parent.mkdir(parents=True, exist_ok=True)
        lang = "id" if route.startswith("id/") else "en"
        target.write_text(document(public_url, lang, watch=route.endswith("android/")), encoding="utf-8")
