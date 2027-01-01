"""ArSonMix Academy: one typed content source, static routes, no runtime backend."""
from pathlib import Path
import json
import re
import shutil
from html import escape
from public_fx_pages import FX_PAGES, localized_fx_item
from academy_native_media import build_native_media
from public_community import community_support_block

ROOT = Path(__file__).resolve().parents[1]
CONTENT = ROOT / "content/academy.json"
SECTIONS = {
    "learn": ("Learn mixing", "Learn the essentials of digital audio mixing, from first sound to advanced routing."),
    "guide": ("User guide", "Find practical instructions for mixer controls, devices, channels and sessions."),
    "workflows": ("Workflows", "Build a mix for karaoke, live vocals, streaming or guitar."),
    "help": ("Help center", "Solve common audio problems by following the signal."),
}
ID_SECTIONS = {
    "learn": ("Belajar mixing", "Pelajari dasar mixer digital, mulai dari suara pertama."),
    "guide": ("Panduan", "Gunakan kontrol dan routing ArSonMix."),
    "workflows": ("Workflow", "Buat pengaturan audio sesuai kebutuhan."),
    "help": ("Bantuan", "Temukan solusi dengan mengikuti jalur suara."),
}
IMAGES = {"console-overview.jpg": (1920, 1032),
          "console-routing.jpg": (1196, 389), "console-faders.jpg": (1060, 355)}
IMAGES.update({f["image"]: (f["width"], f["height"]) for f in FX_PAGES})
IMAGES["factory-arsoncomp-full.png"] = (612, 580)
IMAGES["factory-arsonverb-v1.0.1.png"] = (1180, 545)
IMAGES["academy-editor-arson-eq.jpg"] = (900, 535)
IMAGES["academy-editor-reverb-sis.jpg"] = (1120, 430)
IMAGES["academy-editor-vocal-delay-v2.jpg"] = (1240, 600)
IMAGES["academy-editor-reverb-sis-return.jpg"] = (1120, 430)
IMAGES["academy-editor-vocal-delay-return.jpg"] = (1240, 600)
IMAGES["academy-editor-anti-noiz.jpg"] = (572, 737)
IMAGES["academy-editor-auto-ducker.jpg"] = (720, 409)
IMAGES["academy-editor-de-ezzer.jpg"] = (640, 531)
IMAGES["arsonlink-consent.webp"] = (472, 398)
IMAGES["arsonlink-invite.webp"] = (472, 398)
IMAGES["arsonlink-mixer.webp"] = (1254, 950)
IMAGES["arsonlink-session-status.webp"] = (1100, 95)
ANNOTATIONS = {"console-overview.jpg":[[11,28,"INPUT GAIN","GAIN input"],[32,40,"WIRE","WIRE"],[15,72,"FADER","FADER"],[95,66,"MAIN","MAIN"]],"console-routing.jpg":[[23,24,"INPUT GAIN","GAIN input"],[35,55,"WIRE","WIRE"],[61,82,"PAN / MUTE / SOLO","PAN / MUTE / SOLO"]],"console-faders.jpg":[[23,13,"MUTE / SOLO / PFL","MUTE / SOLO / PFL"],[37,19,"LEVEL READOUT","BACAAN LEVEL"],[39,48,"FADER","FADER"],[48,65,"METER","METER"]],"fx-editor-compressor.jpg":[[5,28,"RATIO","RATIO"],[5,56,"THRESHOLD","THRESHOLD"],[42,46,"TRANSFER CURVE","KURVA TRANSFER"],[61,42,"IN / OUT / GR","IN / OUT / GR"],[74,35,"GAIN","GAIN"],[88,35,"MIX","MIX"],[74,61,"ATTACK","ATTACK"],[88,61,"RELEASE","RELEASE"],[5,82,"KNEE","KNEE"]]}
KINDS = {"tutorial", "explanation", "reference", "how-to"}
FX_ROUTES = {"effects/" + x["slug"] + "/" for x in FX_PAGES}
# Source registry expressions, not picker marketing count. Legacy Vocal Throw shares the Vocal Delay guide.
NATIVE_FX_GUIDES = {"ChannelEqProcessor::catalogIdentity":"channel-eq","GraphicEq31Processor::catalogIdentity":"graphic-eq31","ChannelCompressorProcessor::catalogIdentity":"compressor","AutoDuckerProcessor::catalogIdentity":"auto-ducker","AntiNoizProcessor::catalogIdentity":"anti-noiz","ChannelHarmonyProcessor::catalogIdentity":"harmonice","VocalThrowProcessor::catalogIdentity":"vocal-delay","vocal_delay::JuceVocalDelayProcessor::catalogIdentity":"vocal-delay","vocal_delay::JuceVocalDelayProcessor::wetReturnIdentity":"vocal-delay-return","VocalReverbProcessor::catalogIdentity":"reverb-sis","VocalReverbProcessor::alosisIdentity":"reverb-sis","VocalReverbProcessor::wetReturnIdentity":"reverb-sis-return","SonKuSpatialProcessor::catalogIdentity":"8d-sonku","ImerSipP92Processor::catalogIdentity":"immersib","GuitarRigProcessor::catalogIdentity":"guitar-fx","DeEzzerProcessor::catalogIdentity":"de-ezzer"}
FX_GUIDE_GROUPS = [["Tone & dynamics","Tone & dinamika",["channel-eq","graphic-eq31","compressor","auto-ducker"]],["Voice & restoration","Vokal & restorasi",["harmonice","anti-noiz","de-ezzer"]],["Space & timing","Ruang & timing",["reverb-sis","vocal-delay","8d-sonku","immersib"]],["Guitar","Gitar",["guitar-fx"]],["Shared FX returns","FX return bersama",["reverb-sis-return","vocal-delay-return"]]]
FX_GUIDE_SLUGS = set(NATIVE_FX_GUIDES.values())
FACTORY_GUIDES = ["arson-comp","arson-verb"]

# Curated sequences, not tracked completion.
LEARNING_PATHS = [
  [
    "first-mix",
    "Your first mix",
    "Mix pertama",
    "Install and get a balanced signal.",
    "Instal dan dapatkan sinyal seimbang.",
    [
      "guide/installation/",
      "guide/audio-setup/",
      "learn/quick-start/",
      "learn/audio-fundamentals/",
      "guide/channels/",
      "learn/mixing-basics/"
    ]
  ],
  [
    "routing",
    "Routing & monitoring",
    "Routing & monitoring",
    "Understand buses, sends and physical destinations.",
    "Pahami bus, send dan tujuan fisik.",
    [
      "learn/signal-routing/",
      "guide/wire-routing/",
      "guide/aux-bus-send/",
      "guide/sends-on-faders/",
      "guide/output-matrix/",
      "guide/monitoring/",
      "learn/advanced-mixing/"
    ]
  ],
  [
    "vocals",
    "Vocals & effects",
    "Vokal & efek",
    "Build a practical vocal chain.",
    "Bangun chain vokal praktis.",
    [
      "learn/audio-effects/",
      "guide/plugin-manager/",
      "learn/fx-chain/",
      "guide/fx-channel-eq/",
      "guide/fx-compressor/",
      "guide/fx-de-ezzer/",
      "guide/fx-reverb-sis/",
      "workflows/live-vocals/"
    ]
  ],
  [
    "streaming",
    "Stream & record",
    "Streaming & rekaman",
    "Prepare program, receiver and latency-aware setup.",
    "Siapkan program, penerima dan setup sadar latency.",
    [
      "guide/external-output/",
      "workflows/obs-streaming/",
      "workflows/tiktok-live/",
      "workflows/low-latency-streaming/",
      "workflows/mix-minus/",
      "workflows/podcast/"
    ]
  ],
  [
    "performance",
    "Play & perform",
    "Bermain & tampil",
    "Prepare backing tracks, guitar tone and sessions.",
    "Siapkan backing track, tone gitar dan session.",
    [
      "guide/arson-player/",
      "workflows/karaoke/",
      "guide/fx-guitar-fx/",
      "workflows/guitar/",
      "guide/sessions/"
    ]
  ],
  [
    "troubleshoot",
    "Find and fix problems",
    "Cari dan atasi masalah",
    "Isolate the failing checkpoint.",
    "Isolasi checkpoint yang gagal.",
    [
      "help/no-sound/",
      "help/routing-diagnostics/",
      "help/audio-devices/",
      "help/audio-latency/",
      "help/audio-crackling/",
      "help/plugin-issues/"
    ]
  ]
]




def load_articles(path=CONTENT):
    data = json.loads(path.read_text(encoding="utf-8"))
    if data.get("schemaVersion") != 1 or not isinstance(data.get("articles"), list):
        raise ValueError("Invalid Academy schema")
    articles = {}
    for a in data["articles"]:
        route = a["path"]
        if (not re.fullmatch(r"(?:id/)?(?:learn|guide|workflows|help)/[a-z0-9]+(?:-[a-z0-9]+)*/", route)
                or route in articles or a["kind"] not in KINDS):
            raise ValueError("Invalid or duplicate Academy route: " + route)
        for field in ("title", "summary"):
            if not isinstance(a[field], str) or not a[field].strip():
                raise ValueError("Missing article " + field)
        if not isinstance(a["sections"], list) or len(a["sections"]) < 2:
            raise ValueError("Incomplete article: " + route)
        for sec in a["sections"]:
            if not sec["heading"].strip() or not sec["paragraphs"] or not all(
                    isinstance(p, str) and p.strip() for p in sec["paragraphs"]):
                raise ValueError("Empty section: " + route)
        if a["image"] is not None and a["image"] not in IMAGES:
            raise ValueError("Unapproved Academy image: " + route)
        for figure in (a, *a["sections"]):
            if figure.get("image") is not None and figure["image"] not in IMAGES:
                raise ValueError("Unapproved Academy illustration: " + route)
            if figure is not a and figure.get("image") and not all(
                    isinstance(figure.get(k), str) and figure[k].strip() for k in ("image_alt", "image_caption")):
                raise ValueError("Missing illustration accessibility or provenance caption: " + route)
            if figure.get("image") and figure["image"].startswith("arsonlink-") and (
                    a.get("designPreview") is not True or not all(
                        isinstance(figure.get(k), str) and figure[k].strip() for k in ("image_alt", "image_caption"))):
                raise ValueError("ArSonLink concept media must be explicitly identified as design preview: " + route)
        if not isinstance(a["flow"], list) or not all(isinstance(x, str) and x.strip() for x in a["flow"]):
            raise ValueError("Invalid flow: " + route)
        branches = a.get("branches")
        if branches is not None and (not isinstance(branches, list) or len(branches) != 2 or any(
                not isinstance(b, dict) or set(b) != {"label", "stages"} or
                not isinstance(b["label"], str) or not b["label"].strip() or
                not isinstance(b["stages"], list) or len(b["stages"]) < 2 or
                not all(isinstance(s, str) and s.strip() for s in b["stages"]) for b in branches)):
            raise ValueError("Invalid conceptual branches: " + route)
        checks = a.get("flow_checks")
        if checks is not None and (not isinstance(checks, list) or len(checks) != len(a["flow"])
                or len(checks) < 2 or not all(isinstance(v, str) and v.strip() for v in checks)):
            raise ValueError("Invalid flow checkpoints: " + route)
        practice = a.get("practice")
        if practice is not None and (not isinstance(practice, dict) or set(practice) != {"steps","check","troubleshoot"}
                or not isinstance(practice["steps"], list) or len(practice["steps"]) < 3
                or not all(isinstance(x,str) and x.strip() for x in practice["steps"])
                or not all(isinstance(practice[k],str) and practice[k].strip() for k in ("check","troubleshoot"))):
            raise ValueError("Invalid practice: " + route)
        if a.get("lab") is not None and (a["lab"] not in LABS or not practice):
            raise ValueError("Invalid learning lab: " + route)
        controls = a.get("controls", [])
        if not isinstance(controls, list) or any(
                not isinstance(c, dict) or set(c) != {"label", "meaning"} or
                any(not isinstance(v, str) or not v.strip() for v in c.values())
                for c in controls):
            raise ValueError("Invalid control reference: " + route)
        if len({c["label"] for c in controls}) != len(controls):
            raise ValueError("Duplicate control label: " + route)
        if route.removeprefix("id/").startswith("guide/fx-") and (not controls or not (a["image"] or a["flow"])):
            raise ValueError("Incomplete FX reference: " + route)
        articles[route] = a
    for route, a in articles.items():
        if not a["related"] or len(set(a["related"])) != len(a["related"]):
            raise ValueError("Missing or duplicate related links: " + route)
        for related in a["related"]:
            if related == route or related not in articles.keys() | FX_ROUTES | {"effects/"}:
                raise ValueError("Unresolved article link: " + related)
        other = a["translation"]
        if other and (other not in articles or articles[other]["translation"] != route
                      or other.startswith("id/") == route.startswith("id/")):
            raise ValueError("Non-reciprocal translation: " + route)
    for slug in FX_GUIDE_SLUGS:
        for prefix in ("", "id/"):
            if prefix+"guide/fx-"+slug+"/" not in articles:
                raise ValueError("Missing native FX guide: " + slug)
    for slug in FACTORY_GUIDES:
        for prefix in ("", "id/"):
            route = prefix+"guide/factory-"+slug+"/"
            if route not in articles or not articles[route].get("controls") or not articles[route]["flow"]:
                raise ValueError("Missing FactoryFX guide: " + route)
    seen_steps = set()
    for key, en, indo, desc, desc_id, steps in LEARNING_PATHS:
        if len(steps)<2 or seen_steps.intersection(steps) or len(set(steps))!=len(steps):
            raise ValueError("Overlapping or incomplete learning path: "+key)
        seen_steps.update(steps)
        for step in steps:
            for prefix in ("","id/"):
                if prefix+step not in articles:
                    raise ValueError("Missing learning path lesson: "+prefix+step)
    return articles


def category_routes(articles):
    return [prefix + section + "/" for prefix in ("", "id/") for section in SECTIONS
            if any(p.startswith(prefix + section + "/") for p in articles)]


def academy_routes():
    articles = load_articles()
    return [*category_routes(articles), "effects/", "id/effects/", *articles]


def academy_images():
    return {p: tuple(dict.fromkeys([f["image"] for f in (a, *a["sections"]) if f.get("image")]))
            for p,a in load_articles().items() if any(f.get("image") for f in (a, *a["sections"]))}


def lang_of(route):
    return "id" if route.startswith("id/") else "en"


def relative(route, target):
    # Every route is a slash-terminated directory; work on root and project bases.
    return "../" * len(route.strip("/").split("/")) + (target or "")


def esc(value):
    return escape(str(value), quote=True)


def link(route, target, label, attrs=""):
    return '<a href="' + esc(relative(route, target)) + '"' + attrs + '>' + esc(label) + '</a>'


def title_for(target, articles):
    if target in articles:
        return articles[target]["title"]
    if target in ("effects/", "id/effects/"):
        return "Pustaka efek" if target.startswith("id/") else "Effects library"
    for fx in FX_PAGES:
        if target.removeprefix("id/") == "effects/" + fx["slug"] + "/":
            return fx["title"]
    raise ValueError("Unknown title: " + target)


def group_of(route):
    return route.removeprefix("id/").split("/")[0]


def json_script(data):
    return json.dumps(data, ensure_ascii=False).replace("<", "\\u003c")


def search_box(route, prefix, compact=False):
    id_lang = bool(prefix)
    label = "Cari materi dan panduan" if id_lang else "Search lessons and guides"
    inner = '<div class="search" data-index="'+esc(relative(route,prefix+"academy-search.json"))+'" data-root="'+esc(relative(route,""))+'"><label for="query">'+label+'</label><input type="search" id="query" disabled maxlength="160" placeholder="'+("Coba gain, WIRE, output, mikrofon..." if id_lang else "Try gain, WIRE, output, microphone...")+'" autocomplete="off" aria-describedby="search-status"><p id="search-status" role="status" aria-live="polite"></p><ul id="search-results" class="topics" hidden></ul><noscript><p>'+("Pencarian perlu JavaScript. " if id_lang else "Search needs JavaScript. ")+link(route,prefix+"learn/", "Indeks Academy" if id_lang else "Browse Academy index")+'</p></noscript></div>'
    if compact:
        return '<details class="search-disclosure" id="academy-search"><summary>'+("Cari di Academy" if id_lang else "Search Academy")+'</summary>'+inner+'</details>'
    return '<section id="academy-search" aria-label="'+label+'">'+inner+'</section>'


def path_catalog(route, articles, prefix):
    id_lang = bool(prefix)
    body = '<section class="path-catalog" id="learning-paths"><div class="academy-heading"><h2>'+("Pilih tujuan belajar" if id_lang else "Choose your learning path")+'</h2><p>'+("Ikuti urutan atau buka materi yang dibutuhkan." if id_lang else "Follow a sequence or jump to the lesson you need.")+'</p></div><div class="path-grid">'
    for i,(key,en,indo,desc,desc_id,steps) in enumerate(LEARNING_PATHS,1):
        body += '<details class="path-item" id="path-'+key+'"><summary><span class="path-number">'+str(i).zfill(2)+'</span><span><strong>'+esc(indo if id_lang else en)+'</strong><small>'+str(len(steps))+(" materi" if id_lang else " lessons")+'</small></span></summary><p>'+esc(desc_id if id_lang else desc)+'</p><ol>'
        body += "".join("<li>"+link(route,prefix+step,articles[prefix+step]["title"])+"</li>" for step in steps)
        body += "</ol></details>"
    return body+"</div></section>"


def lesson_position(route):
    plain = route.removeprefix("id/")
    for key,en,indo,desc,desc_id,steps in LEARNING_PATHS:
        if plain in steps:
            return key,en,indo,steps,steps.index(plain)
    return None


def lesson_navigation(route, articles, id_lang, position):
    prefix = "id/" if id_lang else ""
    key,en,indo,steps,i = position
    body = '<nav class="lesson-nav" aria-label="'+("Urutan belajar" if id_lang else "Learning sequence")+'"><a class="sequence-label" href="'+esc(relative(route,prefix+"learn/"))+'#path-'+key+'">'+esc(indo if id_lang else en)+' · '+str(i+1)+' / '+str(len(steps))+'</a><div>'
    if i:
        body += '<a rel="prev" href="'+esc(relative(route,prefix+steps[i-1]))+'"><small>'+("← Sebelumnya" if id_lang else "← Previous lesson")+'</small><strong>'+esc(articles[prefix+steps[i-1]]["title"])+'</strong></a>'
    if i+1 < len(steps):
        body += '<a rel="next" href="'+esc(relative(route,prefix+steps[i+1]))+'"><small>'+("Berikutnya →" if id_lang else "Next lesson →")+'</small><strong>'+esc(articles[prefix+steps[i+1]]["title"])+'</strong></a>'
    else:
        body += '<a href="'+esc(relative(route,prefix+"learn/"))+'#learning-paths"><small>'+("Akhir jalur" if id_lang else "End of this path")+'</small><strong>'+("Pilih jalur lain →" if id_lang else "Explore another path →")+'</strong></a>'
    return body+"</div></nav>"


def page_shell(route, title, summary, body, articles, public_url, article=None):
    lang = lang_of(route)
    id_lang = lang == "id"
    prefix = "id/" if id_lang else ""
    sections = ID_SECTIONS if id_lang else SECTIONS
    root = relative(route, "")
    canonical = public_url + route
    section = group_of(route)
    category = prefix + section + "/"
    routes = set(category_routes(articles)) | {"effects/", "id/effects/"}
    nav = "".join(link(route, prefix + key + "/", label,
                       ' aria-current="page"' if key == section else "")
                  for key, (label, _) in sections.items()
                  if prefix + key + "/" in routes)
    nav += link(route, prefix + "effects/", "Efek" if id_lang else "Effects",
                ' aria-current="page"' if section == "effects" else "")
    counterpart = article["translation"] if article else (
        route.removeprefix("id/") if id_lang else "id/" + route)
    if not article and counterpart not in routes:
        counterpart = None
    alternates = ""
    switch = ""
    if counterpart:
        for p in (route, counterpart):
            alternates += '<link rel="alternate" hreflang="' + lang_of(p) + '" href="' + esc(public_url+p) + '">\n'
        switch = link(route, counterpart, "English" if id_lang else "Indonesia",
                      ' class="language-link" lang="' + lang_of(counterpart) + '"')
    crumbs = [{"@type":"ListItem","position":1,"name":"ArSonMix","item":public_url}]
    breadcrumb_html = link(route, prefix, "ArSonMix")
    if article:
        cat_title = sections[section][0]
        crumbs.append({"@type":"ListItem","position":2,"name":cat_title,"item":public_url+category})
        breadcrumb_html += " / " + link(route, category, cat_title)
    crumbs.append({"@type":"ListItem","position":len(crumbs)+1,"name":title,"item":canonical})
    breadcrumb_html += ' / <span aria-current="page">' + esc(title) + '</span>'
    graph = [{"@type":"BreadcrumbList","itemListElement":crumbs}]
    if article:
        graph.append({"@type":"Article","headline":title,"description":summary,
                      "inLanguage":lang,"mainEntityOfPage":canonical,
                      "author":{"@type":"Organization","name":"ArSonMix","url":public_url},
                      "publisher":{"@type":"Organization","name":"ArSonMix","url":public_url}})
    structured = json_script({"@context":"https://schema.org","@graph":graph})
    page_title = title if title.startswith("ArSonMix Academy") else title + " | ArSonMix Academy"
    search_label = "Cari panduan" if id_lang else "Search Academy"
    search_link = '<a href="#academy-search">' + search_label + '</a>'
    compact_search = search_box(route,prefix,compact=True) if article or section != "learn" else ""
    practice_assets = ""
    if article and article.get("practice"):
        practice_assets = '<link rel="stylesheet" href="'+root+'academy-practice.css">\n'
        if article.get("lab"):
            practice_assets += '<script defer src="'+root+'academy-lab.js"></script>\n'
    return f"""<!doctype html>
<html lang="{lang}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="theme-color" content="#0c0d10">
<title>{esc(page_title)}</title>
<meta name="description" content="{esc(summary)}">
<link rel="canonical" href="{esc(canonical)}">
{alternates}<meta property="og:type" content="{'article' if article else 'website'}">
<meta property="og:title" content="{esc(page_title)}">
<meta property="og:description" content="{esc(summary)}">
<meta property="og:url" content="{esc(canonical)}">
<meta property="og:image" content="{esc(public_url+'media/'+((article or {}).get('image') or 'console-overview.jpg'))}">
<meta name="twitter:card" content="summary_large_image">
<link rel="icon" href="{root}favicon.ico">
<link rel="preload" href="{root}fonts/InterVariable.woff2" as="font" type="font/woff2" crossorigin>
<link rel="stylesheet" href="{root}site-design.css">
<link rel="stylesheet" href="{root}academy.css">
{practice_assets}<script type="application/ld+json">{structured}</script>
<script defer src="{root}academy.js"></script>
</head>
<body class="academy">
<a class="skip" href="#content">{'Lewati ke konten' if id_lang else 'Skip to content'}</a>
<header class="top"><div class="top-inner">
<a class="brand" href="{root}{prefix}"><img src="{root}arsonmix-128.png" alt="" width="30" height="30">ArSonMix <span>Academy</span></a>
<nav aria-label="{'Navigasi utama' if id_lang else 'Main navigation'}">{nav}</nav>
<div class="top-actions">{switch}{link(route,prefix+"#download","Unduh" if id_lang else "Download",' class="download"')}</div>
</div></header>
<main id="content" class="shell">
<nav class="crumbs" aria-label="{'Navigasi lokasi' if id_lang else 'Breadcrumb'}">{breadcrumb_html}</nav>
{compact_search}{body}
</main>
<footer><div class="footer-inner">{link(route,prefix,"ArSonMix")} · {search_link} · {link(route,"preview/","Preview mixer" if id_lang else "Mixer preview")} · {link(route,prefix+"#download","Unduh" if id_lang else "Download")} · {link(route,"LICENSE.txt","AGPL-3.0")}</div></footer>
</body></html>
"""


def card(route, target, title, summary):
    return '<li class="topic">' + link(route,target,title) + '<p>' + esc(summary) + '</p></li>'


def visual_card(route, target, article, name, number=None, heading="h3"):
    width, height = IMAGES[name]
    thumb = {"console-overview.jpg": "console-overview-960.jpg",
             "console-routing.jpg": "console-routing-640.jpg"}.get(name, name)
    # Source dimensions on the original are the aspect ratio; thumbnail variants differ only by rounding.
    return ('<a class="visual-lesson" href="'+esc(relative(route,target))+'"><div class="lesson-art"><img src="'+
            esc(relative(route,"media/"+thumb))+'" width="'+str(width)+'" height="'+str(height)+
            '" alt="" loading="lazy" decoding="async"></div><div class="lesson-copy">'+
            ('<span class="lesson-index">'+esc(number)+'</span>' if number else '')+
            '<'+heading+'>'+esc(article["title"])+'</'+heading+'><p>'+esc(article["summary"])+'</p><span class="lesson-arrow" aria-hidden="true">→</span></div></a>')


def visual_path(route, articles, prefix):
    id_lang = bool(prefix)
    paths = [("learn/mixing-basics/", "console-faders.jpg"),
             ("guide/wire-routing/", "console-routing.jpg"),
             ("guide/fx-compressor/", "fx-editor-compressor.jpg")]
    return ('<section class="visual-path" aria-labelledby="visual-path-title"><div class="academy-heading"><div><p class="eyebrow">'+
            ("LANGKAH BERIKUTNYA" if id_lang else "YOUR NEXT STEPS")+'</p><h2 id="visual-path-title">'+
            ("Dari kontrol ke suara" if id_lang else "From controls to sound")+'</h2></div><p>'+
            ("Lihat mixer sebenarnya, lalu coba latihan dan lab konsep." if id_lang else "See the actual mixer, then try exercises and concept labs.")+
            '</p></div><div class="visual-grid">'+''.join(
                visual_card(route,prefix+p,articles[prefix+p],name,f"0{i}")
                for i,(p,name) in enumerate(paths,1))+'</div></section>')


# Original concept glyphs, not editor captures or live measurements.
CONCEPT_PATHS = {
    "auto-ducker":"M5 12 H25 V29 H56 V12 H95 M5 43 H25 L30 35 H54 L60 43 H95",
    "anti-noiz":"M5 29 L11 18 L16 37 L23 13 L29 40 L35 20 L41 32 L47 16 M53 29 Q64 10 75 29 T95 29",
    "de-ezzer":"M5 30 Q25 30 35 15 T55 30 Q68 30 78 24 T95 30",
    "reverb-sis":"M7 43 V9 M20 43 V18 M33 43 V25 M46 43 V30 M59 43 V34 M72 43 V37 M85 43 V40",
    "reverb-sis-return":"M5 10 H34 L50 26 H93 M5 42 H34 L50 26",
    "vocal-delay-return":"M5 43 V10 M27 43 V18 M49 43 V26 M71 43 V34 M93 43 V39",
    "arson-eq":"M5 26 H19 Q32 26 43 12 T65 26 Q78 39 87 26 H95",
    "arson-verb":"M5 43 V9 M18 43 V18 M31 43 V24 M44 43 V29 M57 43 V33 M70 43 V37 M83 43 V40",
}


def fx_row(route, target, a, slug, id_lang):
    if a["image"]:
        return visual_card(route,target,a,a["image"],heading="h4")
    glyph = '<svg viewBox="0 0 100 52" aria-hidden="true"><path d="M5 43 H95" class="concept-axis"/><path d="'+CONCEPT_PATHS[slug]+'"/></svg>'
    return ('<a class="visual-lesson" href="'+esc(relative(route,target))+'"><div class="lesson-art conceptual-art">'+glyph+
            '<span class="concept-label">'+("KONSEP" if id_lang else "CONCEPT")+'</span></div><div class="lesson-copy"><h4>'+
            esc(a["title"])+'</h4><p>'+esc(a["summary"])+'</p><span class="lesson-arrow" aria-hidden="true">→</span></div></a>')


def editor_library(route, articles, prefix):
    id_lang = bool(prefix)
    body = '<div class="fx-library-note">'+("14 Native FX · 2 FactoryFX. Ketersediaan mengikuti versi dan routing." if id_lang else "14 native FX · 2 FactoryFX. Availability depends on version and routing support.")+'</div>'
    body += '<nav class="fx-jump" aria-label="'+("Kategori FX" if id_lang else "FX categories")+'">'+''.join(
        '<a href="#fx-group-'+str(i)+'">'+esc(indo if id_lang else en)+'</a>' for i,(en,indo,_) in enumerate(FX_GUIDE_GROUPS,1)) + '<a href="#fx-factory">FactoryFX</a></nav>'
    for i, (en, indo, slugs) in enumerate(FX_GUIDE_GROUPS,1):
        body += '<section class="fx-library-group" id="fx-group-'+str(i)+'"><h3>'+esc(indo if id_lang else en)+'</h3><div class="visual-grid fx-manual-grid">'
        for slug in slugs:
            target = prefix+"guide/fx-"+slug+"/"
            body += fx_row(route,target,articles[target],slug,id_lang)
        body += '</div></section>'
    body += '<section class="fx-library-group factory-group" id="fx-factory"><h3>'+("FactoryFX · VST3 terpisah" if id_lang else "FactoryFX · separate VST3 modules")+'</h3><p class="fx-library-note">'+("Mengikuti paket rilis yang dipasang; bukan processor native." if id_lang else "Availability depends on the installed release package; these are not native processors.")+'</p><div class="visual-grid fx-manual-grid">'
    for slug in FACTORY_GUIDES:
        target = prefix+"guide/factory-"+slug+"/"
        body += fx_row(route,target,articles[target],slug,id_lang)
    return body+'</div></section>'


def flow_row(stages):
    return '<ol class="signal-nodes">'+''.join(
        '<li><span class="signal-port" aria-hidden="true"></span><span>'+esc(stage)+'</span></li>'
        for stage in stages)+'</ol>'


def screen_figure(route, article, id_lang):
    name = article["image"]
    src = relative(route,"media/"+name)
    width,height = IMAGES[name]
    variants = {"console-overview.jpg": (("console-overview-960.jpg",960),("console-overview-1440.jpg",1440)),
                "console-routing.jpg": (("console-routing-640.jpg",640),)}.get(name,())
    srcset = ""
    if variants:
        srcset = ' srcset="' + ", ".join(relative(route,"media/"+n)+" "+str(w)+"w"
                                          for n,w in (*variants,(name,width))) + '" sizes="(max-width: 800px) 94vw, 760px"'
    label = "Perbesar screenshot" if id_lang else "Enlarge screenshot"
    title = article["title"]
    caption = ("Cuplikan antarmuka ArSonMix. Versi dapat berbeda; bukan bukti audio aktif." if id_lang else
               "ArSonMix interface capture. Versions may differ; not evidence of active audio.")
    if name == "fx-editor-vocal-delay.jpg":
        caption = ("Editor THROW lama; continuous Vocal Delay v2 berbeda." if id_lang else "Legacy THROW editor; continuous Vocal Delay v2 has different controls.") + " " + caption
    if name == "factory-arsoncomp-full.png":
        caption = ("Screenshot dokumentasi ArSonComp upstream v0.2.0; bukan capture host ArSonMix terpasang." if id_lang else "Upstream ArSonComp v0.2.0 documentation capture; not a capture of the installed ArSonMix host.")
    if name == "factory-arsonverb-v1.0.1.png":
        caption = ("Screenshot dokumentasi ArSonVerb v1.0.1 upstream; bukan capture host terpasang." if id_lang else "Upstream ArSonVerb v1.0.1 documentation screenshot; not installed-host capture.")
    if name.startswith("academy-editor-"):
        caption = ("Editor ArSonMix aktual dari Chromium QA dengan data fixture; bukan screenshot Windows atau bukti audio aktif." if id_lang else "Actual ArSonMix editor rendered in Chromium QA with fixture data; not a Windows screenshot or active audio evidence.")
        if name == "academy-editor-auto-ducker.jpg":
            caption += (" Status CHECK EDIT adalah skenario uji." if id_lang else " CHECK EDIT is a test scenario.")
    if name in ("academy-editor-reverb-sis.jpg","academy-editor-vocal-delay-v2.jpg"):
        caption = ("Capture historis editor JUCE asli dari tes Windows; bukan screenshot host terpasang atau bukti PCM." if id_lang else "Historical actual JUCE editor snapshot from a Windows test; not an installed-host screenshot or PCM evidence.")
    if route.removeprefix("id/") in ("guide/fx-reverb-sis-return/","guide/fx-vocal-delay-return/"):
        caption = ("Capture komponen JUCE asli dari registry Return wet-only pada tes Windows; bukan screenshot host terpasang atau bukti PCM. Vocal Delay Return memakai faceplate yang sama dengan insert." if id_lang else "Actual JUCE component snapshot from the wet-only Return registry in Windows testing; not an installed-host screenshot or PCM evidence. Vocal Delay Return shares the insert faceplate.")
    if name == "academy-editor-arson-eq.jpg":
        caption = ("Renderer ArSonEQ v0.1.0 upstream yang dipin, data kurva fixture sintetis; bukan bukti audio atau host terpasang." if id_lang else "Pinned ArSonEQ v0.1.0 upstream renderer with synthetic fixture curves; not audio or installed-host evidence.")
    caption = article.get("image_caption", caption)
    points = ANNOTATIONS.get(name, [])
    # SVG overlay has a stable viewBox and no inline CSS (compatible with static CSP).
    markers = ''
    if points:
        markers = '<svg class="screen-markers" viewBox="0 0 '+str(width)+' '+str(height)+'" aria-hidden="true">'+''.join(
            '<g transform="translate('+str(x*width/100)+' '+str(y*height/100)+')"><circle r="'+str(max(17,width*.014))+
            '"/><text dy=".34em" text-anchor="middle" font-size="'+str(max(19,width*.017))+'">'+str(i)+'</text></g>'
            for i,(x,y,*_) in enumerate(points,1))+'</svg>'
    figure_class = "screen screen-compact" if width <= 500 else "screen"
    body = ('<figure class="'+figure_class+'"><a class="screen-zoom" href="'+esc(src)+'" data-title="'+esc(title)+
            '" aria-label="'+esc(label+' — '+title)+'"><img src="'+esc(src)+'"'+srcset+f' width="{width}" height="{height}"'+
            ' alt="'+esc(article.get("image_alt", "ArSonMix — "+title))+'" loading="lazy" decoding="async">'+markers+
            '<span class="screen-expand" aria-hidden="true">⤢</span></a><figcaption>'+esc(caption)+'</figcaption>')
    if points:
        body += '<ol class="screen-legend">'+''.join('<li><span>'+str(i)+'</span>'+esc(p[3 if id_lang else 2])+'</li>'
                    for i,p in enumerate(points,1))+'</ol>'
    return body+'</figure>'


def category_page(route, articles, public_url):
    lang = lang_of(route)
    id_lang = lang == "id"
    prefix = "id/" if id_lang else ""
    group = group_of(route)
    sections = ID_SECTIONS if id_lang else SECTIONS
    if group == "effects":
        title, summary = ("Pustaka efek", "Jelajahi efek bawaan ArSonMix dan kontrolnya.") if id_lang else ("Effects library", "Explore ArSonMix built-in effects and their controls.")
        body = '<div class="intro"><p class="eyebrow">'+("EFEK" if id_lang else "EFFECTS")+'</p><h1>' + title + '</h1><p>' + summary + '</p></div>'
        body += '<section class="visual-path" id="fx-library"><div class="academy-heading"><h2>'+("Panduan lengkap FX" if id_lang else "Complete FX user guides")+'</h2></div>'+editor_library(route,articles,prefix)+'</section>'
        body += '<section><h2>'+("Detail editor pilihan" if id_lang else "Featured editor details")+'</h2><ul class="topics">'
        items = [localized_fx_item(f) for f in FX_PAGES] if id_lang else FX_PAGES
        body += "".join(card(route,prefix+"effects/"+f["slug"]+"/",f["title"],f["description"]) for f in items)
        body += "</ul></section>"
    else:
        title, summary = sections[group]
        if group == "learn":
            title = "ArSonMix Academy" if not id_lang else "ArSonMix Academy — Bahasa Indonesia"
            summary = ("From your first sound to a confident mix. Learn audio, practice routing and find answers."
                       if not id_lang else "Mulai dari suara pertama. Pelajari mixer, routing, dan solusi audio.")
        body = '<div class="intro"><p class="eyebrow">' + ("LEARN · MIX · CREATE" if not id_lang else "BELAJAR · MIX · BERKREASI") + '</p><h1>' + esc(title) + '</h1><p>' + esc(summary) + '</p></div>'
        if group == "help":
            body += community_support_block(id_lang)
        if group == "learn":
            start = prefix + "learn/quick-start/"
            body += '<section class="start"><div class="start-copy"><p class="eyebrow">' + ("START HERE" if not id_lang else "MULAI DI SINI") + '</p><h2>' + esc(articles[start]["title"]) + '</h2><p>' + esc(articles[start]["summary"]) + '</p>' + link(route,start,"Start learning →" if not id_lang else "Mulai belajar →",' class="primary"') + '</div><div class="start-visual"><img src="' + esc(relative(route,"media/console-overview-960.jpg")) + '" width="960" height="516" alt="" loading="lazy" decoding="async"></div></section>'
            body += '<section class="guide-jump" aria-label="'+("Video pengenalan" if id_lang else "Video introduction")+'"><a href="https://www.youtube.com/watch?v=mFzR9xBzuao" rel="noopener noreferrer">'+("Lihat pengenalan ArSonMix di YouTube" if id_lang else "Watch the ArSonMix introduction on YouTube")+'</a> · '+("Video versi awal; tampilan dapat berbeda." if id_lang else "Earlier version; interface may differ.")+'</section>'
            body += search_box(route,prefix)
            body += '<div class="category-grid">'
            for key,(label,desc) in sections.items():
                target=prefix+key+"/"
                if key != "learn" and target in category_routes(articles):
                    body += '<div>' + link(route,target,label) + '<p>' + esc(desc) + '</p></div>'
            body += '<div>' + link(route,prefix+"effects/","Efek" if id_lang else "Effects library") + '<p>' + ("Jelajahi efek bawaan." if id_lang else "Explore built-in sound effects.") + '</p></div></div>'
        if group == "learn":
            body += path_catalog(route,articles,prefix)
            body += '<section id="labs"><div class="academy-heading"><h2>'+("Lab interaktif" if id_lang else "Interactive audio labs")+'</h2><p>'+("Uji konsep dengan slider dan contoh audio." if id_lang else "Explore audio concepts with sliders and listening examples.")+'</p></div><ul class="topics">'
            for target, lesson in articles.items():
                if target.startswith("id/")==id_lang and lesson.get("lab"):
                    body += card(route,target,LABS[lesson["lab"]]["id" if id_lang else "en"][0],lesson["title"])
            body += '</ul></section>'
            body += '<section id="practice-media"><div class="academy-heading"><h2>'+("Dengar dan praktik langsung" if id_lang else "Listen and practise")+'</h2><p>'+("Contoh DSP asli, tutorial visual, dan sesi offline teruji." if id_lang else "Actual DSP examples, visual tutorial and verified offline sessions.")+'</p></div><ul class="topics">'
            for target,en,indo in (
                ("learn/quick-start/#visual-walkthrough","Visual mixer tutorial","Tutorial visual mixer"),
                ("guide/wire-routing/#wire-practice-video","Actual WIRE interaction tutorial","Tutorial interaksi WIRE asli"),
                ("learn/quick-start/#sample-session","First mix sample session","Contoh sesi mix pertama"),
                ("guide/fx-compressor/#audio-demo","Compressor A/B and sample session","Compressor A/B dan contoh sesi"),
                ("guide/fx-anti-noiz/#audio-demo","Manual Expander A/B","Manual Expander A/B"),
                ("guide/fx-vocal-delay/#audio-demo","Vocal Delay V2 A/B","Vocal Delay V2 A/B")):
                body += '<li class="topic">'+link(route,prefix+target,indo if id_lang else en)+'</li>'
            body += '</ul></section>'
            body += visual_path(route,articles,prefix)
        if group == "guide":
            body += '<p class="guide-jump"><a href="#mixer-guide">'+("Kontrol mixer" if id_lang else "Mixer controls")+'</a> · <a href="#fx-library">'+("Semua manual FX" if id_lang else "All FX manuals")+'</a></p>'
        body += '<section'+(' id="mixer-guide"' if group == "guide" else '')+'><h2>' + (("Kontrol mixer" if id_lang else "Mixer controls") if group == "guide" else ("Materi belajar" if id_lang else "Explore the lessons")) + '</h2><ul class="topics">'
        for target,a in articles.items():
            if target.startswith(route) and not (group == "guide" and target.startswith((prefix+"guide/fx-", prefix+"guide/factory-"))):
                body += card(route,target,a["title"],a["summary"])
        body += '</ul></section>'
        if group == "guide":
            body += '<section class="visual-path" id="fx-library"><div class="academy-heading"><div><p class="eyebrow">FX</p><h2>'+("Manual plugin" if id_lang else "Plugin manuals")+'</h2></div></div>'+editor_library(route,articles,prefix)+'</section>'
    if group == "learn":
        body += community_support_block(id_lang)
    return page_shell(route,title,summary,body,articles,public_url)


def practice_block(article, id_lang):
    practice = article["practice"]
    body = '<section id="practice" class="practice-block"><p class="practice-kicker">'+("LATIHAN PRAKTIS" if id_lang else "PRACTICAL EXERCISE")+'</p><h2>'+("Coba pada mix Anda" if id_lang else "Try it on your mix")+'</h2><ol class="practice-steps">'
    body += "".join('<li><span>'+str(i).zfill(2)+'</span><p>'+esc(step)+'</p></li>' for i,step in enumerate(practice["steps"],1))
    body += '</ol><div class="practice-result"><div><h3>'+("Hasil yang diharapkan" if id_lang else "What to expect")+'</h3><p>'+esc(practice["check"])+'</p></div><div><h3>'+("Jika hasil berbeda" if id_lang else "If it sounds wrong")+'</h3><p>'+esc(practice["troubleshoot"])+'</p></div></div></section>'
    return body


LABS = {
    "gain": {
        "en": ("Gain staging", "Add gain and fader in dB for a single ideal signal. Hardware clipping is not repaired by a later fader.",
               "Example: −18 dBFS + 6 dB input gain − 3 dB fader = −15 dBFS. The model omits summing and dynamics."),
        "id": ("Gain staging", "Jumlahkan gain dan fader dalam dB untuk satu sinyal ideal. Clipping hardware tidak diperbaiki oleh fader sesudahnya.",
               "Contoh: −18 dBFS + 6 dB gain input − 3 dB fader = −15 dBFS. Model tidak mencakup summing dan dinamika."),
        "fields": [("input","Source peak","Peak sumber",-60,0,1,-18,"dBFS"),("gain","Input gain","Gain input",-12,24,1,6,"dB"),("fader","Fader","Fader",-36,12,1,-3,"dB")],
        "readouts": [("stage","After gain","Setelah gain"),("out","After fader","Setelah fader"),("margin","Output headroom","Headroom output")]},
    "compressor": {
        "en": ("Compression transfer", "Explore the ideal static hard-knee response. Attack, release, knee smoothing, detection and make-up are omitted.",
               "Example: −6 dBFS input, −18 dB threshold, 4:1 ratio → −15 dBFS output and 9 dB gain reduction."),
        "id": ("Transfer kompresi", "Jelajahi respons statis hard-knee ideal. Attack, release, knee smoothing, detection dan make-up tidak dimodelkan.",
               "Contoh: input −6 dBFS, threshold −18 dB, ratio 4:1 → output −15 dBFS dan reduksi gain 9 dB."),
        "fields": [("input","Input level","Level input",-60,0,1,-6,"dBFS"),("threshold","Threshold","Threshold",-48,0,1,-18,"dB"),("ratio","Ratio","Ratio",1,20,0.5,4,":1")],
        "readouts": [("out","Output","Output"),("gr","Gain reduction","Reduksi gain")]},
    "eq": {
        "en": ("One bell filter", "Explore a theoretical digital peaking EQ at 48 kHz, not the exact ArSonMix multi-band transfer or a spectrum of real audio.",
               "Example: center 1000 Hz, gain −6 dB, Q 1: response at the center is −6 dB. Increasing Q narrows the affected region."),
        "id": ("Satu filter bell", "Jelajahi EQ peaking digital teoretis pada 48 kHz, bukan transfer multi-band ArSonMix atau spektrum audio nyata.",
               "Contoh: pusat 1000 Hz, gain −6 dB, Q 1: respons di pusat −6 dB. Q lebih tinggi mempersempit wilayah terdampak."),
        "fields": [("freq","Center frequency","Frekuensi pusat",100,8000,10,1000,"Hz"),("gain","Bell gain","Gain bell",-12,12,0.5,-6,"dB"),("q","Q","Q",0.3,8,0.1,1,"")],
        "readouts": [("center","Center response","Respons pusat"),("octave","At twice the center","Pada dua kali frekuensi pusat")]}
}


LABS.update({
  "gate": {
    "en": [
      "Downward expander",
      "Static downward expansion below threshold, not Anti Noiz spectral processing.",
      "−40 dBFS input, −30 dBFS threshold, 2:1 → −50 dBFS."
    ],
    "id": [
      "Downward expander",
      "Ekspansi statis di bawah threshold, bukan pemrosesan spektral Anti Noiz.",
      "Input −40 dBFS, threshold −30 dBFS, 2:1 → −50 dBFS."
    ],
    "fields": [
      [
        "input",
        "Input",
        "Input",
        -60,
        0,
        1,
        -40,
        "dBFS"
      ],
      [
        "threshold",
        "Threshold",
        "Threshold",
        -50,
        -10,
        1,
        -30,
        "dBFS"
      ],
      [
        "ratio",
        "Expansion",
        "Ekspansi",
        1,
        4,
        0.5,
        2,
        ":1"
      ]
    ],
    "readouts": [
      [
        "out",
        "Output",
        "Output"
      ],
      [
        "gr",
        "Attenuation",
        "Atenuasi"
      ]
    ]
  },
  "ducker": {
    "en": [
      "Sidechain attenuation",
      "Ideal key above threshold reduces the target by a fixed depth; timing and detection omitted.",
      "Key −18 dBFS, threshold −30 dBFS, target −12 dBFS, depth 9 dB → −21 dBFS."
    ],
    "id": [
      "Atenuasi sidechain",
      "Key ideal di atas threshold mengurangi target sebesar depth; tanpa timing dan detection.",
      "Key −18 dBFS, threshold −30 dBFS, target −12 dBFS, depth 9 dB → −21 dBFS."
    ],
    "fields": [
      [
        "key",
        "Key level",
        "Level key",
        -60,
        0,
        1,
        -18,
        "dBFS"
      ],
      [
        "threshold",
        "Threshold",
        "Threshold",
        -50,
        -10,
        1,
        -30,
        "dBFS"
      ],
      [
        "depth",
        "Depth",
        "Depth",
        0,
        24,
        1,
        9,
        "dB"
      ]
    ],
    "readouts": [
      [
        "out",
        "Target (dry −12 dBFS)",
        "Target (dry −12 dBFS)"
      ],
      [
        "gr",
        "Reduction",
        "Reduksi"
      ]
    ]
  },
  "reverb": {
    "en": [
      "Reverb decay",
      "Ideal exponential amplitude envelope; RT60 is time to lose 60 dB, not a product algorithm.",
      "RT60 2 s → −30 dB at 1 s."
    ],
    "id": [
      "Decay reverb",
      "Envelope amplitudo eksponensial ideal; RT60 waktu turun 60 dB, bukan algoritma produk.",
      "RT60 2 s → −30 dB pada 1 s."
    ],
    "fields": [
      [
        "rt",
        "RT60",
        "RT60",
        0.5,
        4,
        0.5,
        2,
        "s"
      ],
      [
        "time",
        "Observation",
        "Observasi",
        0,
        4,
        0.1,
        1,
        "s"
      ]
    ],
    "readouts": [
      [
        "level",
        "Tail level (floor −90)",
        "Level tail (floor −90)"
      ],
      [
        "rt",
        "RT60",
        "RT60"
      ]
    ]
  },
  "delay": {
    "en": [
      "Tempo and echoes",
      "Ideal quarter-note delay with amplitude feedback; no filtering or ducking.",
      "120 BPM → 500 ms; 50% feedback loses about 6 dB per repeat."
    ],
    "id": [
      "Tempo dan echo",
      "Delay not seperempat ideal dengan feedback amplitudo; tanpa filter atau ducking.",
      "120 BPM → 500 ms; feedback 50% turun sekitar 6 dB setiap repeat."
    ],
    "fields": [
      [
        "bpm",
        "Tempo",
        "Tempo",
        60,
        180,
        1,
        120,
        "BPM"
      ],
      [
        "feedback",
        "Feedback",
        "Feedback",
        0,
        90,
        5,
        50,
        "%"
      ]
    ],
    "readouts": [
      [
        "ms",
        "Quarter note",
        "Not seperempat"
      ],
      [
        "repeat",
        "Next echo (floor −90)",
        "Echo berikutnya (floor −90)"
      ]
    ]
  },
  "pan": {
    "en": [
      "Constant-power pan",
      "Ideal equal-power mono panning, not the exact mixer pan law.",
      "Center: each side receives 50% of power, about −3 dB."
    ],
    "id": [
      "Pan constant-power",
      "Pan mono equal-power ideal, bukan hukum pan aktual mixer.",
      "Center: tiap sisi mendapat 50% daya, sekitar −3 dB."
    ],
    "fields": [
      [
        "pan",
        "Pan (−100 L / +100 R)",
        "Pan (−100 L / +100 R)",
        -100,
        100,
        1,
        0,
        "%"
      ]
    ],
    "readouts": [
      [
        "left",
        "Left power",
        "Daya kiri"
      ],
      [
        "right",
        "Right power",
        "Daya kanan"
      ]
    ]
  },
  "sum": {
    "en": [
      "Signal summing",
      "Two equal-frequency, equal-amplitude coherent tones; real music is more complex.",
      "Two −12 dBFS tones in phase yield about −6 dBFS; opposite phase cancels ideally."
    ],
    "id": [
      "Penjumlahan sinyal",
      "Dua tone koheren dengan frekuensi dan amplitudo sama; musik nyata lebih kompleks.",
      "Dua tone −12 dBFS sefase menghasilkan sekitar −6 dBFS; fase berlawanan membatalkan ideal."
    ],
    "fields": [
      [
        "phase",
        "Phase offset",
        "Offset fase",
        0,
        180,
        1,
        0,
        "°"
      ]
    ],
    "readouts": [
      [
        "out",
        "Combined peak (floor −90)",
        "Peak gabungan (floor −90)"
      ]
    ]
  },
  "latency": {
    "en": [
      "Buffer time",
      "Samples / sample rate is one buffer duration, not measured round-trip latency.",
      "128 samples at 48 kHz = 2.67 ms per buffer."
    ],
    "id": [
      "Waktu buffer",
      "Sampel / sample rate adalah durasi satu buffer, bukan round-trip terukur.",
      "128 sampel pada 48 kHz = 2,67 ms per buffer."
    ],
    "fields": [
      [
        "samples",
        "Buffer samples",
        "Sampel buffer",
        64,
        1024,
        64,
        128,
        "samples"
      ],
      [
        "rate",
        "Sample rate",
        "Sample rate",
        32000,
        96000,
        8000,
        48000,
        "Hz"
      ]
    ],
    "readouts": [
      [
        "ms",
        "One buffer",
        "Satu buffer"
      ]
    ]
  },
  "send": {
    "en": [
      "PRE / POST send",
      "Compare ideal post-insert pre-fader and post-fader levels; route assumed enabled.",
      "Source −18 dBFS, send −6 dB, fader −12 dB: PRE −24, POST −36 dBFS."
    ],
    "id": [
      "Send PRE / POST",
      "Bandingkan level post-insert pre-fader dan post-fader; route diasumsikan ON.",
      "Sumber −18 dBFS, send −6 dB, fader −12 dB: PRE −24, POST −36 dBFS."
    ],
    "fields": [
      [
        "fader",
        "Source fader",
        "Fader sumber",
        -36,
        6,
        1,
        -12,
        "dB"
      ],
      [
        "send",
        "Send gain",
        "Gain send",
        -36,
        0,
        1,
        -6,
        "dB"
      ]
    ],
    "readouts": [
      [
        "pre",
        "PRE",
        "PRE"
      ],
      [
        "post",
        "POST",
        "POST"
      ]
    ]
  }
})

DEMO_ROUTES = {"guide/fx-compressor/":"compression","guide/fx-anti-noiz/":"expansion","guide/fx-vocal-delay/":"echo"}

def demo_block(route, id_lang):
    key = DEMO_ROUTES[route.removeprefix("id/")]
    title = "Dengar perbedaannya" if id_lang else "Hear the difference"
    note = ("Audio sintetis dengan model sederhana, bukan output DSP ArSonMix. Mulai dengan volume rendah. Tidak ada autoplay." if id_lang else "Synthetic audio through a simple teaching model, not ArSonMix DSP output. Start at low listening volume. No autoplay.")
    body = '<section class="practice-block audio-demo" id="audio-demo"><h2>'+title+'</h2><p>'+note+'</p>'
    for side, en, indo in (("dry","Before","Sebelum"),("wet","After","Sesudah")):
        target = "academy-media/"+key+"-"+side+".wav"
        body += '<div><h3>'+ (indo if id_lang else en)+'</h3><audio controls preload="none" src="'+esc(relative(route,target))+'" aria-label="'+(indo if id_lang else en)+'"></audio><p>'+link(route,target,"Unduh WAV" if id_lang else "Download WAV",' download')+'</p></div>'
    native = {"compression":"native-compression","expansion":"native-expansion","echo":"native-echo"}[key]
    settings = {
        "compression": ("Threshold −20 dB · ratio 4:1 · attack 10 ms · release 120 ms · knee 6 dB · makeup 0 dB.",
                        "Threshold −20 dB · ratio 4:1 · attack 10 ms · release 120 ms · knee 6 dB · makeup 0 dB."),
        "expansion": ("Manual Expander core only: threshold −32 dB · ratio 3:1 · range 30 dB · hold 50 ms. No spectral noise reduction.",
                      "Hanya core Manual Expander: threshold −32 dB · ratio 3:1 · range 30 dB · hold 50 ms. Tanpa pengurangan noise spektral."),
        "echo": ("Vocal Delay V2 core: 400 ms · feedback 35% · echo 50% · ping-pong · duck/filter off.",
                 "Core Vocal Delay V2: 400 ms · feedback 35% · echo 50% · ping-pong · duck/filter off.")
    }
    body += '<h3>'+("Hasil DSP asli (offline)" if id_lang else "Actual DSP output (offline)")+'</h3><p>'+(
        "Sinyal uji sintetis yang sama, diproses oleh core C++ ArSonMix; bukan suara manusia, bukan rekaman aplikasi Windows, tanpa normalisasi level."
        if id_lang else "The same synthetic test signal, processed by ArSonMix C++ cores; not a human recording, Windows app capture or loudness-normalized demo.")+'</p><p>'+settings[key][int(id_lang)]+'</p>'
    for side,en,indo in (("dry","Original signal","Sinyal asli"),("wet","Processed signal","Sinyal diproses")):
        target="academy-media/"+native+"-"+side+".wav"
        label=indo if id_lang else en
        body += '<div><h3>'+label+'</h3><audio controls preload="none" src="'+esc(relative(route,target))+'" aria-label="'+label+'"></audio><p>'+link(route,target,"Unduh WAV" if id_lang else "Download WAV",' download')+'</p></div>'
    body += '<p>'+link(route,"academy-media/native-provenance.json","Sumber dan checksum" if id_lang else "Source and checksums")+'</p>'
    return body+"</section>"


def lab_block(key, id_lang):
    model = LABS[key]
    title, explanation, example = model["id" if id_lang else "en"]
    body = '<section id="learning-lab" class="learning-lab" data-lab="'+key+'"><p class="practice-kicker">'+("LAB KONSEP" if id_lang else "CONCEPT LAB")+'</p><h2>'+esc(title)+'</h2><p>'+esc(explanation)+'</p><p class="lab-example">'+esc(example)+'</p>'
    body += '<div class="lab-interactive" hidden><div class="lab-plot"><svg viewBox="0 0 360 188" role="img" aria-label="'+esc(title)+'"><g class="lab-grid"></g><path class="lab-reference"/><path class="lab-curve"/><circle class="lab-point" r="4"/><g class="lab-labels"></g></svg></div><div class="lab-controls">'
    for name,en,indo,lo,hi,step,default,unit in model["fields"]:
        field = "lab-"+name
        body += '<label for="'+field+'"><span>'+esc(indo if id_lang else en)+' <output for="'+field+'"></output></span><input id="'+field+'" data-param="'+name+'" data-unit="'+esc(unit)+'" type="range" min="'+str(lo)+'" max="'+str(hi)+'" step="'+str(step)+'" value="'+str(default)+'"></label>'
    body += '<div class="lab-readouts">'
    for name,en,indo in model["readouts"]:
        body += '<div><small>'+esc(indo if id_lang else en)+'</small><output data-reading="'+name+'"></output></div>'
    body += '</div><p class="lab-status" role="status"></p><button type="button" class="lab-reset">'+("Reset contoh" if id_lang else "Reset example")+'</button></div></div><p class="lab-note">'+("Simulasi matematika tanpa audio, mikrofon, atau pengaturan mixer nyata." if id_lang else "Mathematical illustration only. No audio, microphone access or mixer settings.")+'</p></section>'
    return body


# Four matched captions, shared between the transcript and native VTT tracks.
WALKTHROUGH_STEPS = (
    (0,5,"Identify the channel strips, FX rack, meters and MAIN output.","Kenali channel strip, FX rack, meter, dan output MAIN."),
    (5,10,"Trace the WIRE connections from input to destination.","Telusuri koneksi WIRE dari input hingga tujuan."),
    (10,15,"Start at low monitoring level. Raise faders gradually while checking meters.","Mulai dengan level monitoring rendah. Naikkan fader perlahan sambil memeriksa meter."),
    (15,20,"Open Vocal Delay V2 and compare subtle echo with bypass. Start at low echo level.","Buka Vocal Delay V2 dan bandingkan echo halus dengan bypass. Mulai dengan level echo rendah."),
)

def walkthrough_block(route, id_lang):
    body = '<section class="practice-block audio-demo" id="visual-walkthrough"><h2>'+(
        "Tutorial visual: mengenal mixer" if id_lang else "Visual tutorial: explore the mixer")+'</h2><p>'+(
        "Video 20 detik tanpa narasi suara, dirangkai dari tangkapan layar editor asli. Ini bukan rekaman interaksi live; ikuti langkah lengkap di bawah."
        if id_lang else "A 20-second silent slideshow using actual mixer screenshots. This is not a live interaction recording; follow the full steps below.")+'</p>'
    body += '<video controls preload="none" playsinline width="640" height="360" class="academy-walkthrough-video" poster="'+esc(relative(route,"media/console-overview-960.jpg"))+'"><source src="'+esc(relative(route,"academy-media/first-mix-walkthrough.webm"))+'" type="video/webm">'
    for lang,label in (("en","English"),("id","Bahasa Indonesia")):
        body += '<track kind="captions" src="'+esc(relative(route,"academy-media/first-mix-"+lang+".vtt"))+'" srclang="'+lang+'" label="'+label+'"'+(' default' if lang==("id" if id_lang else "en") else '')+'>'
    body += '</video><p>'+link(route,"academy-media/first-mix-walkthrough.webm","Unduh video" if id_lang else "Download video",' download')+'</p>'
    body += '<ol class="practice-steps">'+''.join('<li><span>'+str(i+1)+'</span><p>'+esc(row[3 if id_lang else 2])+'</p></li>' for i,row in enumerate(WALKTHROUGH_STEPS))+'</ol>'
    return body+"</section>"

def write_walkthrough_captions(out):
    for lang,column in (("en",2),("id",3)):
        text="WEBVTT\n\n"
        for start,end,*_ in WALKTHROUGH_STEPS:
            row=next(r for r in WALKTHROUGH_STEPS if r[0]==start)
            text+=f"00:00:{start:02d}.000 --> 00:00:{end:02d}.000\n"+row[column]+"\n\n"
        (out/("first-mix-"+lang+".vtt")).write_text(text,encoding="utf-8")


# Timecodes measured from the actual recorded browser interaction.
WIRE_PRACTICE_STEPS = [[0,3.322,"Open the official browser preview. No hardware or PCM is connected.","Buka preview browser resmi. Tidak ada hardware atau PCM yang terhubung."],[3.322,5.666,"Expand the WIRE workspace.","Buka area kerja WIRE."],[5.666,10.604,"Drag CH 8 OUT to CH 3 IN. Confirm the connection and its gain knob.","Tarik OUT CH 8 ke IN CH 3. Pastikan koneksi dan knob gain muncul."],[10.604,18.125,"Toggle MUTE on CH 1, then return it to its original state.","Aktifkan MUTE pada CH 1, lalu kembalikan ke kondisi awal."]]
def wire_practice_block(route, id_lang):
    body = '<section class="practice-block audio-demo" id="wire-practice-video"><h2>'+(
        "Praktik WIRE: interaksi nyata di browser" if id_lang else "WIRE practice: real browser interaction")+'</h2><p>'+(
        "Rekaman Chromium dari preview resmi: buka WIRE, sambungkan CH 8 ke CH 3 dan gunakan MUTE. Tanpa audio, hardware, atau host Windows terpasang."
        if id_lang else "Chromium recording of the official preview: open WIRE, connect CH 8 to CH 3 and operate MUTE. No audio, hardware or installed Windows host.")+'</p>'
    body += '<video controls preload="none" playsinline width="1280" height="686" class="academy-walkthrough-video" poster="'+esc(relative(route,"media/console-overview-960.jpg"))+'"><source src="'+esc(relative(route,"academy-media/wire-practice.webm"))+'" type="video/webm">'
    for lang,label in (("en","English"),("id","Bahasa Indonesia")):
        body += '<track kind="captions" src="'+esc(relative(route,"academy-media/wire-practice-"+lang+".vtt"))+'" srclang="'+lang+'" label="'+label+'"'+(' default' if lang==("id" if id_lang else "en") else '')+'>'
    body += '</video><p>'+link(route,"academy-media/wire-practice.webm","Unduh video" if id_lang else "Download video",' download')+'</p>'
    body += '<ol class="practice-steps">'+''.join('<li><span>'+str(i+1)+'</span><p>'+esc(row[3 if id_lang else 2])+'</p></li>' for i,row in enumerate(WIRE_PRACTICE_STEPS))+'</ol>'
    return body+"</section>"

def write_wire_captions(out):
    def stamp(seconds):
        ms=round(seconds*1000)
        return f"{ms//3600000:02d}:{(ms//60000)%60:02d}:{(ms//1000)%60:02d}.{ms%1000:03d}"
    for lang,column in (("en",2),("id",3)):
        text="WEBVTT\n\n"
        for row in WIRE_PRACTICE_STEPS:
            text+=stamp(row[0])+" --> "+stamp(row[1])+"\n"+row[column]+"\n\n"
        (out/("wire-practice-"+lang+".vtt")).write_text(text,encoding="utf-8")

SAMPLE_SESSIONS = {
    "learn/quick-start/": ("first-mix.smix", "First mix — vocal and backing", "Mix pertama — vokal dan musik",
        "Named Vocal and Backing channels for a first routing exercise.",
        "Channel Vocal dan Backing sudah diberi nama untuk latihan routing pertama."),
    "guide/fx-compressor/": ("vocal-compressor.smix", "Vocal compressor exercise", "Latihan compressor vokal",
        "Adds a planned built-in compressor reference to Vocal. Set the compressor parameters after opening; no saved processor-state blob.",
        "Menambahkan referensi compressor bawaan pada Vocal. Atur parameter setelah membuka; tidak menyimpan blob state processor."),
}

def sample_session_block(route, id_lang):
    name,en,indo,desc,desc_id = SAMPLE_SESSIONS[route.removeprefix("id/")]
    return '<section class="practice-block" id="sample-session"><h2>'+("Sample session" if not id_lang else "Contoh sesi")+'</h2><h3>'+esc(indo if id_lang else en)+'</h3><p>'+esc(desc_id if id_lang else desc)+'</p><p>'+(
        "Dibuat dan diuji buka ulang dengan codec native Windows ArSonMix pada commit sumber yang tercatat. Sesi offline, tanpa binding perangkat atau plugin eksternal, MAIN muted. Uji baca dan reload workspace juga lulus dengan codec native Windows dari source tag publik v0.5.0-alpha.33; bukan pengujian binary installer atau perangkat fisik. Simpan cadangan sesi Anda, buka file melalui aplikasi, pilih perangkat dan cek routing sebelum mengaktifkan MAIN."
        if id_lang else "Created and reopened with the native Windows ArSonMix codec at the recorded source commit. Offline session, no device binding or external plugins, MAIN muted. Read and workspace reload also passed with the Windows native codec from public source tag v0.5.0-alpha.33; not an installed-binary or physical-device test. Back up your existing session, open the file in the app, select devices and verify routing before enabling MAIN.")+'</p><p>'+link(route,"academy-media/"+name,("Unduh "+name if id_lang else "Download "+name),' download')+' · '+link(route,"academy-media/native-provenance.json","Provenance" if not id_lang else "Sumber dan checksum")+'</p></section>'

def article_page(route, article, articles, public_url):
    lang = lang_of(route)
    id_lang = lang == "id"
    title, summary = article["title"], article["summary"]
    toc = "".join(f'<li><a href="#section-{i}">{esc(s["heading"])}</a></li>'
                  for i,s in enumerate(article["sections"],1))
    if article.get("controls"):
        toc += '<li><a href="#control-reference">' + ("Referensi kontrol" if id_lang else "Control reference") + '</a></li>'
    if article.get("lab"):
        toc += '<li><a href="#learning-lab">'+("Lab konsep" if id_lang else "Concept lab")+'</a></li>'
    if route.removeprefix("id/") in DEMO_ROUTES:
        toc += '<li><a href="#audio-demo">'+("Demo audio" if id_lang else "Audio demonstration")+'</a></li>'
    if route.removeprefix("id/") in SAMPLE_SESSIONS:
        toc += '<li><a href="#sample-session">'+("Contoh sesi" if id_lang else "Sample session")+'</a></li>'
    if route.removeprefix("id/") == "guide/wire-routing/":
        toc += '<li><a href="#wire-practice-video">'+("Video praktik WIRE" if id_lang else "WIRE practice video")+'</a></li>'
    if route.removeprefix("id/") == "learn/quick-start/":
        toc += '<li><a href="#visual-walkthrough">'+("Tutorial visual" if id_lang else "Visual tutorial")+'</a></li>'
    if article.get("practice"):
        toc += '<li><a href="#practice">'+("Latihan praktis" if id_lang else "Practical exercise")+'</a></li>'
    eyebrow = ("DALAM PENGEMBANGAN" if id_lang else "IN DEVELOPMENT") if article.get("designPreview") is True else article["kind"].replace("-"," ").upper()
    body = '<div class="article-layout"><article><div class="intro"><p class="eyebrow">' + esc(eyebrow) + '</p><h1>' + esc(title) + '</h1><p>' + esc(summary) + '</p></div>'
    position = lesson_position(route)
    if position:
        key,en,indo,steps,i = position
        body += '<p class="sequence-top">'+link(route,("id/" if id_lang else "")+"learn/#path-"+key,indo if id_lang else en)+' · '+str(i+1)+' / '+str(len(steps))+'</p>'
    body += '<details class="mobile-toc"><summary>'+("Pada halaman ini" if id_lang else "On this page")+'</summary><ol>'+toc+'</ol></details>'
    if article.get("flow_checks"):
        label = "Telusuri jalur sinyal" if id_lang else "Explore the signal path"
        instruction = ("Buka setiap tahap untuk memeriksa jalur. Ini diagram pembelajaran, bukan meter audio live." if id_lang else
                       "Expand each stage to check the path. This is a learning diagram, not a live audio meter.")
        body += '<section class="flow-lab" aria-label="'+esc(label)+'"><h2>'+esc(label)+'</h2><p>'+esc(instruction)+'</p><ol>'
        for i, (stage, check) in enumerate(zip(article["flow"], article["flow_checks"]), 1):
            body += '<li><details><summary><span class="flow-step">'+str(i)+'</span><span>'+esc(stage)+'</span></summary><p>'+esc(check)+'</p></details></li>'
        body += '</ol></section>'
    elif article["flow"]:
        body += '<figure class="signal-diagram">'+flow_row(article["flow"])+'<figcaption>'+("Ilustrasi konsep, bukan meter audio live." if id_lang else "Conceptual signal path, not a live audio meter.")+'</figcaption></figure>'
    if article.get("branches"):
        body += '<figure class="signal-diagram split-diagram">'+''.join(
            '<div class="signal-branch"><h3>'+esc(b["label"])+'</h3>'+flow_row(b["stages"])+'</div>'
            for b in article["branches"])+'<figcaption>'+("Dua jalur konseptual; bergantung dukungan perangkat." if id_lang else "Two conceptual paths; depends on device support.")+'</figcaption></figure>'
    if article["image"]:
        body += screen_figure(route,article,id_lang)
    for i,sec in enumerate(article["sections"],1):
        body += '<section id="section-'+str(i)+'"><h2>'+esc(sec["heading"])+'</h2>'
        body += "".join("<p>"+esc(p)+"</p>" for p in sec["paragraphs"])
        if sec.get("image"):
            body += screen_figure(route, {"title": sec["heading"], "image": sec["image"],
                                         "image_alt": sec["image_alt"], "image_caption": sec["image_caption"]}, id_lang)
        body += "</section>"
    if article.get("controls"):
        body += '<section id="control-reference" class="control-reference"><h2>' + ("Referensi kontrol" if id_lang else "Control reference") + '</h2>'
        body += '<p>' + ("Nama kontrol mengikuti editor; rentang yang dicantumkan mengikuti sumber yang ditinjau. Versi lain dapat berbeda." if id_lang else "Labels follow the reviewed editor; stated ranges are source-based. Other versions may differ.") + '</p><dl>'
        body += "".join('<div><dt>'+esc(c["label"])+'</dt><dd>'+esc(c["meaning"])+'</dd></div>' for c in article["controls"]) + '</dl></section>'
    if article.get("lab"):
        body += lab_block(article["lab"], id_lang)
    if route.removeprefix("id/") in DEMO_ROUTES:
        body += demo_block(route,id_lang)
    if route.removeprefix("id/") == "learn/quick-start/":
        body += walkthrough_block(route,id_lang)
    if route.removeprefix("id/") == "guide/wire-routing/":
        body += wire_practice_block(route,id_lang)
    if route.removeprefix("id/") in SAMPLE_SESSIONS:
        body += sample_session_block(route,id_lang)
    if article.get("practice"):
        body += practice_block(article, id_lang)
        body += '<p class="practice-download">'+link(route,route+"practice.txt","Unduh langkah latihan (.txt)" if id_lang else "Download practice steps (.txt)",' download')+'</p>'
    if position:
        body += lesson_navigation(route,articles,id_lang,position)
    body += '<section class="related"><h2>' + ("Materi terkait" if id_lang else "Related reading") + '</h2><ul>'
    related = [("id/"+p if id_lang and p.startswith("effects/") else p) for p in article["related"]]
    if route.removeprefix("id/") == "guide/plugin-manager/":
        related = [p for p in related if not p.removeprefix("id/").startswith(("guide/fx-","guide/factory-"))]
        body += "<li>"+link(route,("id/" if id_lang else "")+"guide/", "Semua manual FX" if id_lang else "All FX manuals")+"</li>"
    if position:
        key,en,indo,steps,i = position
        prefix = "id/" if id_lang else ""
        adjacent = {prefix+steps[n] for n in (i-1,i+1) if 0 <= n < len(steps)}
        related = [p for p in related if p not in adjacent]
    body += "".join("<li>"+link(route,p,title_for(p,articles))+"</li>" for p in related[:4])
    body += "</ul>"
    if len(related)>4:
        body += '<details class="more-reading"><summary>'+("Materi lainnya" if id_lang else "More related reading")+'</summary><ul>'+ "".join("<li>"+link(route,p,title_for(p,articles))+"</li>" for p in related[4:])+"</ul></details>"
    body += "</section>"
    if group_of(route) == "help":
        body += community_support_block(id_lang)
    body += "</article><aside><nav aria-label=\"Table of contents\"><strong>" + ("Pada halaman ini" if id_lang else "On this page") + "</strong><ol>"+toc+"</ol></nav>"
    body += '<nav aria-label="More lessons"><strong>' + ("Jelajahi" if id_lang else "Explore") + '</strong><ul>'
    category = ("id/" if id_lang else "") + group_of(route) + "/"
    body += "<li>"+link(route,category,"Semua materi" if id_lang else "All lessons in this section")+"</li>"
    for sibling, lesson in articles.items():
        if sibling.startswith(category) and (group_of(route) != "guide" or
                sibling.startswith((category+"fx-", category+"factory-")) == route.startswith((category+"fx-", category+"factory-"))):
            body += "<li>"+link(route,sibling,lesson["title"],' aria-current="page"' if sibling==route else "")+"</li>"
    body += "<li>"+link(route,"preview/","Mixer preview")+"</li></ul></nav></aside></div>"
    return page_shell(route,title,summary,body,articles,public_url,article)


def build_academy(destination, public_url):
    articles = load_articles()
    pages = {p:category_page(p,articles,public_url) for p in category_routes(articles)+["effects/", "id/effects/"]}
    pages.update({p:article_page(p,a,articles,public_url) for p,a in articles.items()})
    for p, html in pages.items():
        dest = destination / p / "index.html"
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(html,encoding="utf-8")
        if p in articles and articles[p].get("practice"):
            a = articles[p]
            q = a["practice"]
            (dest.parent/"practice.txt").write_text(a["title"]+"\n\n"+"\n".join(str(i)+". "+x for i,x in enumerate(q["steps"],1))+"\n\n"+q["check"]+"\n"+q["troubleshoot"]+"\n",encoding="utf-8")
    from academy_audio_examples import build_audio
    build_audio(destination/"academy-media")
    build_native_media(destination/"academy-media")
    write_walkthrough_captions(destination/"academy-media")
    write_wire_captions(destination/"academy-media")
    for prefix in ("","id/"):
        rows = [{"path":p,"title":a["title"],"summary":a["summary"],
                 "text":" ".join(s["heading"]+" "+" ".join(s["paragraphs"]) for s in a["sections"]) + " " + " ".join(c["label"]+" "+c["meaning"] for c in a.get("controls", [])) + " " + " ".join(a["flow"] + a.get("flow_checks", [])) + " " + " ".join(b["label"]+" "+" ".join(b["stages"]) for b in a.get("branches", [])) + " " + " ".join(a.get("practice", {}).get("steps", [])) + " " + a.get("practice", {}).get("check", "") + " " + a.get("practice", {}).get("troubleshoot", "")}
                for p,a in articles.items() if lang_of(p)==("id" if prefix else "en")]
        items = [localized_fx_item(f) for f in FX_PAGES] if prefix else FX_PAGES
        rows += [{"path":prefix+"effects/"+f["slug"]+"/","title":f["title"],"summary":f["description"],
                  "text":f["introduction"]+" "+" ".join(f["details"])} for f in items]
        (destination/prefix/"academy-search.json").write_text(
            json.dumps(rows,ensure_ascii=False,separators=(",",":")),encoding="utf-8")
    for name in ("academy.css","academy.js","academy-practice.css","academy-lab.js"):
        shutil.copyfile(ROOT/"site"/name,destination/name)
