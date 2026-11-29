"""Search-indexable, honest ArSonMix built-in FX guides for the public website.

These are *documentation* pages, never alternative mixer renderers. Keep native
screen evidence separate from independently verified DSP/installer claims.
"""
from html import escape
from pathlib import Path
import json

FX_PAGES = (
    dict(slug="8d-sonku", title="8D-SonKu", category="Spatial headphones / 8D audio",
         seo="8D-SonKu 8D Audio Effect | ArSonMix Digital Mixer",
         description="Explore ArSonMix 8D-SonKu, a built-in 8D audio plugin for headphone spatial effects. See original orbit controls and the free digital mixer.",
         headline="Move sound around your headphones.",
         introduction="8D-SonKu is a built-in 8D audio plugin for positioning and moving sound around a headphone listening field. Its editor makes the direction and movement controls visible rather than hiding them inside a preset name.",
         details=("Try the direction and movement controls to position sound around you.", "Use headphones when evaluating spatial placement and movement.", "Adjust levels carefully; spatial effects do not replace routing and output setup."),
         image="fx-editor-8d-sonku.jpg", width=790, height=604, origin="Effect interface preview",
         related=("vocal-delay", "immersib")),
    dict(slug="vocal-delay", title="Vocal Delay", category="Voice / creative timing",
         seo="Vocal Delay Built-in Audio Effect | ArSonMix Mixer",
         description="Discover ArSonMix Vocal Delay for live voice and expressive delay throws. Explore the original editor and timing controls before downloading the free digital mixer.",
         headline="Make every phrase leave a trace.",
         introduction="Vocal Delay V2 adds continuous echo and expressive phrase timing, with Singer and Expert views. The current editor offers TIME, REPEATS, ECHO LEVEL, HIT and TAIL controls.",
         details=("Start with a quiet echo. Use HIT for a phrase accent and TAIL to manage the delay tail.", "Use delay sparingly to keep spoken words and vocals intelligible.", "Manage effect power and level through the mixer FX workflow."),
         image="academy-editor-vocal-delay-v2.jpg", width=1240, height=600, origin="Actual JUCE Vocal Delay V2 test snapshot; no live PCM",
         related=("harmonice", "compressor")),
    dict(slug="harmonice", title="Harmonice", category="Voice / harmony & doubling",
         seo="Harmonice Vocal Harmony Effect | ArSonMix",
         description="Meet Harmonice, ArSonMix's built-in vocal harmony and doubling effect. View its key wheel and original Windows editor resources.",
         headline="Create a fuller vocal texture.",
         introduction="Harmonice is the vocal harmony and doubling effect in ArSonMix. Its editor presents musical key selection and harmony-related controls in one view so you can work on vocal layers without leaving the mixer.",
         details=("Choose the musical key of your song before adding harmony voices.", "Start with a simple vocal arrangement before adding more layers.", "Check the effect in context of the main vocal and master output."),
         image="fx-editor-harmonice.jpg", width=800, height=346, origin="Effect interface preview",
         related=("vocal-delay", "channel-eq")),
    dict(slug="channel-eq", title="Parametric EQ", category="Tone / frequency shaping",
         seo="Parametric EQ Built-in Effect | ArSonMix Mixer",
         description="See ArSonMix Parametric EQ: visual frequency response and channel tone controls inside the free and open-source digital mixer.",
         headline="Find the space in every channel.",
         introduction="Parametric EQ provides a visual place to shape a channel's frequency balance. The original editor combines filter controls with a response curve so EQ adjustments are easier to understand.",
         details=("Use the response curve to see which frequencies you are boosting or cutting.", "Make small changes while comparing the dry and processed channel.", "Use EQ alongside channel gain and the mix balance."),
         image="fx-editor-channel-eq.jpg", width=795, height=424, origin="Effect interface preview",
         related=("graphic-eq31", "compressor")),
    dict(slug="compressor", title="Compressor", category="Dynamics / level control",
         seo="Compressor Built-in Dynamics Effect | ArSonMix",
         description="Explore the Compressor built into ArSonMix, with a visual dynamics curve and familiar level-control parameters for live audio mixing.",
         headline="Keep dynamic sound under control.",
         introduction="The built-in Compressor helps shape signal dynamics as part of the digital mix workflow. Its editor displays a transfer curve and compression parameters so the relationship between input and output levels remains visible.",
         details=("Start with gentle compression and listen to how loud and quiet parts change.", "Compare processed level with bypassed level at safe monitoring volume.", "Adjust the channel input gain and fader to keep the overall level comfortable."),
         image="fx-editor-compressor.jpg", width=795, height=377, origin="Effect interface preview",
         related=("channel-eq", "vocal-delay")),
    dict(slug="graphic-eq31", title="Graphic EQ 31", category="Tone / 31-band equalizer",
         seo="31-Band Graphic EQ Audio Effect | ArSonMix",
         description="Explore ArSonMix Graphic EQ 31, a built-in 31-band equalizer with hardware-style sliders and clearly labeled frequency bands.",
         headline="Shape the spectrum, band by band.",
         introduction="Graphic EQ 31 displays thirty-one frequency bands in a single hardware-style equalizer panel. It is designed for people who prefer seeing many fixed-band tone adjustments at once.",
         details=("Find the frequency sliders for the part of the sound you want to adjust.", "Make controlled changes to individual bands.", "Use the equalizer in the context of overall output balance."),
         image="fx-editor-graphic-eq31.jpg", width=1430, height=280, origin="Effect interface preview",
         related=("channel-eq", "compressor")),
    dict(slug="immersib", title="ImmerSIB", category="Venue / concert spatial enhancement",
         seo="ImmerSIB Concert & Venue Spatial Audio Effect | ArSonMix",
         description="Explore ImmerSIB concert halls, cinema, arena and front-row listening scenes in the ArSonMix digital mixer.",
         headline="Explore the sound of a venue.",
         introduction="ImmerSIB presents concert, theater and arena-inspired listening scenes in a dedicated native Windows editor. Its visible controls include stage width, distance, early room, late room, spatial mix and master gain.",
         details=("Choose a listening scene and compare how it sounds in the desktop app.", "Adjust stage width, distance and room sound to suit your music.", "Start at a comfortable listening level and adjust the effect mix gradually."),
         image="fx-editor-immersib-concert-front-row-xl.jpg", width=937, height=610, origin="Windows app screenshot",
         related=("8d-sonku", "guitar-fx")),
    dict(slug="guitar-fx", title="Guitar FX Rig", category="Guitar / amplifier tone",
         seo="Guitar FX Rig and Amplifier Editor | ArSonMix",
         description="See the real Guitar FX Rig native Windows editor in ArSonMix, including gate, overdrive, amplifier, cabinet and Clean Studio tone controls.",
         headline="Your guitar tone, in one rig.",
         introduction="Guitar FX Rig brings a visible signal-chain layout into ArSonMix, with gate, overdrive, amplifier and cabinet sections. The Clean Studio screenshot highlights the black-and-copper amplifier controls and selectable factory tone ideas.",
         details=("Review the gate, overdrive, amplifier and cabinet chain in the editor.", "Explore the Clean Studio, Warm Blues, Vintage Crunch and Modern Lead visual tone choices.", "Connect your guitar to a compatible input and start at a low level when trying the effect."),
         image="fx-editor-guitar-rig-clean-studio.jpg", width=1062, height=672, origin="Guitar FX controls — shown with audio processing inactive (DSP OFFLINE and PCM OFFLINE)",
         related=("channel-eq", "compressor")),
)
FX_SLUGS = tuple(item["slug"] for item in FX_PAGES)
MAP = {item["slug"]: item for item in FX_PAGES}
SCENES = (
    ("Front Row Power", "fx-editor-immersib-front-row-power.jpg"),
    ("Symphonic Palace", "fx-editor-immersib-symphonic-palace.jpg"),
    ("Velvet Cinema", "fx-editor-immersib-velvet-cinema.jpg"),
    ("Arena Thunder", "fx-editor-immersib-arena-thunder.jpg"),
    ("Royal Concert Hall", "fx-editor-immersib-royal-concert-hall.jpg"),
    ("Concert Front Row XL", "fx-editor-immersib-concert-front-row-xl.jpg"),
)


def page_html(item, public_url):
    path = "effects/" + item["slug"] + "/"
    canonical = public_url + path
    main_image = public_url + "media/" + item["image"]
    title = escape(item["seo"])
    description = escape(item["description"], quote=True)
    name = escape(item["title"])
    cat = escape(item["category"])
    intro = escape(item["introduction"])
    details = "".join("<li>" + escape(line) + "</li>" for line in item["details"])
    related = "".join(
        '<a class="detail-related" href="../' + escape(key) + '/">'
        + escape(MAP[key]["title"]) + '<span aria-hidden="true">↗</span></a>'
        for key in item["related"]
    )
    gallery = ""
    if item["slug"] == "immersib":
        gallery = ('<section class="detail-scenes" aria-labelledby="scenes-title">'
                   '<div class="detail-section-title"><span>LISTENING SCENES</span>'
                   '<h2 id="scenes-title">ImmerSIB listening scenes</h2>'
                   '<p>See six examples of the scene controls. '
                   'Try the scenes in the desktop app.</p></div>'
                   '<div class="detail-scene-grid">'
                   + "".join(
                       '<a href="../../media/' + file + '" target="_blank" rel="noopener">'
                       '<img src="../../media/' + file + '" width="937" height="610" '
                       'loading="lazy" decoding="async" alt="ImmerSIB Windows native editor, '
                       + escape(label) + ' listening scene">'
                       '<span>' + escape(label) + '</span></a>'
                       for label, file in SCENES
                   ) + '</div></section>')
    structured = json.dumps({
        "@context": "https://schema.org", "@type": "BreadcrumbList",
        "itemListElement": [
            {"@type": "ListItem", "position": 1, "name": "ArSonMix", "item": public_url},
            {"@type": "ListItem", "position": 2, "name": "Built-in FX", "item": public_url + "#effects"},
            {"@type": "ListItem", "position": 3, "name": item["title"], "item": canonical},
        ]
    }, ensure_ascii=False).replace("<", "\\u003c")
    return f'''<!doctype html>
<html lang="en">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta name="theme-color" content="#0c0d10">
  <meta name="description" content="{description}">
  <link rel="canonical" href="{canonical}">
  <meta property="og:type" content="article">
  <meta property="og:title" content="{title}">
  <meta property="og:description" content="{description}">
  <meta property="og:url" content="{canonical}">
  <meta property="og:image" content="{main_image}">
  <meta name="twitter:card" content="summary_large_image">
  <title>{title}</title>
  <link rel="icon" href="../../favicon.ico" sizes="any">
  <link rel="preload" href="../../fonts/InterVariable.woff2" as="font" type="font/woff2" crossorigin>
  <link rel="stylesheet" href="../../site-design.css">
  <link rel="stylesheet" href="../../landing.css">
  <link rel="stylesheet" href="../../fx-detail.css">
  <script type="application/ld+json">{structured}</script>
</head>
<body class="fx-detail-page">
  <a class="skip-link" href="#detail-content">Skip to content</a>
  <header class="detail-topbar">
    <div class="detail-wrap detail-topbar-content">
      <a class="detail-brand" href="../../" aria-label="ArSonMix home"><img src="../../arsonmix-128.png" width="32" height="32" alt="" aria-hidden="true">Ar<span>Son</span>Mix</a>
      <nav aria-label="Effect navigation"><a href="../../effects/">All built-in FX</a><a href="../../learn/">Academy</a><a href="../../preview/">Mixer preview</a><a class="detail-cta" href="../../#download">Free download</a></nav>
    </div>
  </header>
  <main class="detail-wrap" id="detail-content">
    <nav class="detail-crumbs" aria-label="Breadcrumb"><a href="../../">Home</a><span>/</span><a href="../../#effects">Built-in FX</a><span>/</span><span aria-current="page">{name}</span></nav>
    <section class="detail-hero">
      <div class="detail-intro">
        <span class="detail-kicker">{cat}</span>
        <h1>{name}</h1>
        <p class="detail-headline">{escape(item["headline"])}</p>
        <p class="detail-description">{intro}</p>
        <div class="detail-actions"><a class="btn btn-primary" href="../../#download">Get ArSonMix</a><a class="btn btn-outline" href="../../preview/">Explore mixer</a></div>
      </div>
      <figure class="detail-preview">
        <a href="../../media/{escape(item["image"])}" target="_blank" rel="noopener" aria-label="Open full {name} editor screenshot">
          <img src="../../media/{escape(item["image"])}" width="{item["width"]}" height="{item["height"]}" decoding="async" fetchpriority="high" alt="ArSonMix {name} effect editor, {cat}">
        </a>
        <figcaption>{escape(item["origin"])}</figcaption>
      </figure>
    </section>
    <section class="detail-guidance" aria-labelledby="detail-guide">
      <div><span class="detail-kicker">GET STARTED</span><h2 id="detail-guide">Try the effect.</h2><p>Open the desktop app, connect your audio device and add {name} to a channel. Start at a low listening level.</p><div class="detail-actions"><a class="btn btn-primary" href="../../guide/fx-{item['slug']}/">Read the full user guide</a><a class="btn btn-outline" href="../../id/guide/fx-{item['slug']}/" lang="id">Panduan Bahasa Indonesia</a></div></div>
      <ol>{details}</ol>
    </section>
    {gallery}
    <section class="detail-more" aria-labelledby="related-effects"><div><span class="detail-kicker">CONTINUE DISCOVERING</span><h2 id="related-effects">More built-in audio effects</h2></div><div class="detail-links">{related}</div></section>
  </main>
  <footer class="detail-footer"><div class="detail-wrap"><span>ArSonMix — Free and open-source digital mixer</span><a href="../../">Home</a><a href="../../#download">Downloads</a><a href="../../LICENSE.txt">AGPL-3.0 license</a></div></footer>
</body>
</html>
'''



# Localized marketing copy retains the authoritative product identifiers and
# screenshot metadata in FX_PAGES.
FX_ID_COPY = json.loads(r'''{
  "8d-sonku": [
    "Spasial headphone / audio 8D",
    "Efek audio 8D-SonKu",
    "Jelajahi 8D-SonKu, plugin audio 8D bawaan ArSonMix untuk efek spasial headphone. Lihat kontrol orbit dan mixer digital gratis.",
    "Gerakkan suara mengelilingi headphone Anda.",
    "8D-SonKu adalah plugin audio 8D bawaan untuk memosisikan dan menggerakkan suara dalam bidang dengar headphone. Editornya menampilkan kontrol arah dan gerakan, bukan sekadar nama preset.",
    [
      "Coba kontrol arah dan gerakan untuk memosisikan suara di sekeliling Anda.",
      "Gunakan headphone saat menilai posisi dan gerakan spasial.",
      "Atur level dengan hati-hati; efek spasial tidak menggantikan pengaturan routing dan output."
    ],
    "Preview antarmuka efek"
  ],
  "vocal-delay": [
    "Vokal / timing kreatif",
    "Efek audio Vocal Delay bawaan",
    "Jelajahi Vocal Delay ArSonMix untuk vokal live dan aksen delay yang ekspresif. Pelajari editor dan kontrol timing sebelum mengunduh mixer digital gratis.",
    "Beri jejak pada setiap frasa.",
    "Vocal Delay V2 menambahkan echo kontinu dan pengaturan timing frasa yang ekspresif melalui tampilan Singer dan Expert. Editor terkini menyediakan kontrol TIME, REPEATS, ECHO LEVEL, HIT, dan TAIL.",
    [
      "Mulai dengan echo pelan. Gunakan HIT untuk aksen frasa dan TAIL untuk mengelola ekor delay.",
      "Gunakan delay secukupnya agar ucapan dan vokal tetap jelas.",
      "Kelola power dan level efek melalui alur kerja FX mixer."
    ],
    "Snapshot pengujian JUCE Vocal Delay V2 asli; tanpa PCM live"
  ],
  "harmonice": [
    "Vokal / harmoni & doubling",
    "Efek harmoni vokal Harmonice",
    "Kenali Harmonice, efek harmoni dan doubling vokal bawaan ArSonMix. Lihat roda key musik dan antarmuka editor asli.",
    "Buat tekstur vokal lebih penuh.",
    "Harmonice merupakan efek harmoni dan doubling vokal dalam ArSonMix. Editornya menyajikan pemilihan key musik dan kontrol harmoni dalam satu tampilan agar Anda dapat mengatur lapisan vokal tanpa meninggalkan mixer.",
    [
      "Pilih key musik lagu sebelum menambahkan suara harmoni.",
      "Mulai dengan aransemen vokal sederhana sebelum menambahkan lebih banyak lapisan.",
      "Periksa efek bersama vokal utama dan output master."
    ],
    "Preview antarmuka efek"
  ],
  "channel-eq": [
    "Tone / pembentukan frekuensi",
    "Efek Parametric EQ bawaan",
    "Lihat Parametric EQ ArSonMix: respons frekuensi visual dan kontrol tone channel di dalam mixer digital gratis dan open source.",
    "Temukan ruang bagi setiap channel.",
    "Parametric EQ menyediakan tampilan visual untuk membentuk keseimbangan frekuensi channel. Editor asli menggabungkan kontrol filter dengan kurva respons agar penyesuaian EQ lebih mudah dipahami.",
    [
      "Gunakan kurva respons untuk melihat frekuensi yang dinaikkan atau diturunkan.",
      "Lakukan perubahan kecil sambil membandingkan sinyal asli dan hasil pemrosesan.",
      "Gunakan EQ bersama pengaturan gain channel dan keseimbangan mix."
    ],
    "Preview antarmuka efek"
  ],
  "compressor": [
    "Dinamika / kontrol level",
    "Efek dinamika Compressor bawaan",
    "Jelajahi Compressor bawaan ArSonMix, dengan kurva dinamika visual dan parameter kontrol level untuk mixing audio live.",
    "Kendalikan dinamika suara.",
    "Compressor bawaan membantu membentuk dinamika sinyal dalam alur kerja mixer digital. Editornya menampilkan kurva transfer dan parameter kompresi agar hubungan level input dan output terlihat.",
    [
      "Mulai dengan kompresi ringan dan dengarkan perubahan bagian keras dan pelan.",
      "Bandingkan level hasil pemrosesan dan bypass pada volume monitoring yang aman.",
      "Atur gain input serta fader channel agar level keseluruhan nyaman."
    ],
    "Preview antarmuka efek"
  ],
  "graphic-eq31": [
    "Tone / equalizer 31 band",
    "Efek Graphic EQ 31 band",
    "Jelajahi Graphic EQ 31 ArSonMix, equalizer 31 band bawaan dengan slider bergaya hardware dan label frekuensi yang jelas.",
    "Bentuk spektrum, band demi band.",
    "Graphic EQ 31 menampilkan 31 band frekuensi dalam satu panel equalizer bergaya hardware. Dirancang bagi pengguna yang ingin melihat banyak penyesuaian tone pada band tetap sekaligus.",
    [
      "Temukan slider frekuensi untuk bagian suara yang ingin diatur.",
      "Lakukan perubahan terukur pada setiap band.",
      "Gunakan equalizer dengan memperhatikan keseimbangan output keseluruhan."
    ],
    "Preview antarmuka efek"
  ],
  "immersib": [
    "Venue / peningkatan spasial konser",
    "Efek audio spasial venue ImmerSIB",
    "Jelajahi scene gedung konser, bioskop, arena, dan barisan depan ImmerSIB pada mixer digital ArSonMix.",
    "Jelajahi karakter suara suatu venue.",
    "ImmerSIB menghadirkan scene dengar yang terinspirasi konser, teater, dan arena dalam editor native Windows. Kontrolnya meliputi stage width, distance, early room, late room, spatial mix, dan master gain.",
    [
      "Pilih scene dan bandingkan suaranya dalam aplikasi desktop.",
      "Atur stage width, distance, dan karakter ruang sesuai musik.",
      "Mulai dari level dengar yang nyaman, lalu atur effect mix secara bertahap."
    ],
    "Tangkapan layar aplikasi Windows"
  ],
  "guitar-fx": [
    "Gitar / karakter amplifier",
    "Guitar FX Rig dan editor amplifier",
    "Lihat editor native Windows Guitar FX Rig asli di ArSonMix, termasuk gate, overdrive, amplifier, cabinet, dan kontrol tone Clean Studio.",
    "Karakter gitar Anda, dalam satu rig.",
    "Guitar FX Rig menghadirkan rantai sinyal visual dalam ArSonMix, dengan bagian gate, overdrive, amplifier, dan cabinet. Screenshot Clean Studio memperlihatkan kontrol amplifier hitam-tembaga dan pilihan tone bawaan.",
    [
      "Pelajari rantai gate, overdrive, amplifier, dan cabinet pada editor.",
      "Jelajahi pilihan tone Clean Studio, Warm Blues, Vintage Crunch, dan Modern Lead.",
      "Hubungkan gitar ke input yang kompatibel dan mulai dari level rendah saat mencoba efek."
    ],
    "Kontrol Guitar FX — ditampilkan saat pemrosesan audio tidak aktif (DSP OFFLINE dan PCM OFFLINE)"
  ]
}''')
FX_COMMON_ID = json.loads(r'''{
  "Effect navigation": "Navigasi efek",
  "All built-in FX": "Semua FX bawaan",
  "Free download": "Unduh gratis",
  "Breadcrumb": "Navigasi lokasi",
  "Home": "Beranda",
  "Get ArSonMix": "Unduh ArSonMix",
  "GET STARTED": "MULAI",
  "Try the effect.": "Coba efek ini.",
  "Read the full user guide": "Baca panduan lengkap",
  "Panduan Bahasa Indonesia": "English user guide",
  "CONTINUE DISCOVERING": "JELAJAHI LEBIH LANJUT",
  "More built-in audio effects": "Efek audio bawaan lainnya",
  "ArSonMix — Free and open-source digital mixer": "ArSonMix — Mixer digital gratis dan open source",
  "ArSonMix home": "Beranda ArSonMix",
  "LISTENING SCENES": "SCENE DENGAR",
  "ImmerSIB listening scenes": "Scene dengar ImmerSIB",
  "See six examples of the scene controls. Try the scenes in the desktop app.": "Lihat enam contoh kontrol scene. Coba scene tersebut dalam aplikasi desktop."
}''')

def localized_fx_item(item):
    category, seo, description, headline, introduction, details, origin = FX_ID_COPY[item["slug"]]
    return dict(item, category=category, seo=seo+" | ArSonMix", description=description,
                headline=headline, introduction=introduction, details=details, origin=origin)

def bilingual_fx_page(item, public_url, id_lang=False):
    import re
    from public_locale import localize_copy
    slug = item["slug"]
    route = "effects/" + slug + "/"
    base = public_url + route
    id_url = public_url + "id/" + route
    current = localized_fx_item(item) if id_lang else item
    html = page_html(current, public_url)
    alternates = ('<link rel="alternate" hreflang="en" href="'+base+'">\n'
                  '<link rel="alternate" hreflang="id" href="'+id_url+'">')
    html = html.replace("</head>", alternates+"\n</head>",1)
    if not id_lang:
        return html.replace('<nav aria-label="Effect navigation">','<nav aria-label="Effect navigation"><a class="locale-switch" href="../../id/'+route+'" lang="id">ID</a>',1)
    html = html.replace('<html lang="en">','<html lang="id">',1)
    html = html.replace('<link rel="canonical" href="'+base+'">','<link rel="canonical" href="'+id_url+'">',1)
    html = html.replace('<meta property="og:url" content="'+base+'">','<meta property="og:url" content="'+id_url+'">',1)
    html = html.replace('href="../../id/guide/', 'href="../../../guide/').replace('lang="id">Panduan Bahasa Indonesia','lang="en">Panduan Bahasa Indonesia')
    html = re.sub(r'(?<![\w./])\.\./\.\./(?=(?:media/|fonts/|preview/|favicon|arsonmix-128\.png|LICENSE\.txt|[\w.-]+\.css))','../../../',html)
    name = current["title"]
    extra = dict(FX_COMMON_ID)
    extra["Open full "+name+" editor screenshot"] = "Buka tangkapan layar editor "+name+" lengkap"
    extra["ArSonMix "+name+" effect editor, "+current["category"]] = "Editor efek ArSonMix "+name+", "+current["category"]
    extra["Open the desktop app, connect your audio device and add "+name+" to a channel. Start at a low listening level."] = "Buka aplikasi desktop, hubungkan perangkat audio, lalu tambahkan "+name+" ke channel. Mulai dari level dengar rendah."
    for label,_ in SCENES:
        extra["ImmerSIB Windows native editor, "+label+" listening scene"] = "Editor native Windows ImmerSIB, scene "+label
    html = localize_copy(html, extra)
    html = html.replace('<nav aria-label="Navigasi efek">','<nav aria-label="Navigasi efek"><a class="locale-switch" href="../../../'+route+'" lang="en">EN</a>',1)
    def breadcrumb(m):
        value = json.loads(m.group(2))
        entries = value["itemListElement"]
        entries[0]["item"] = public_url+"id/"
        entries[1]["name"] = "FX bawaan"
        entries[1]["item"] = public_url+"id/#effects"
        entries[2]["item"] = id_url
        return m.group(1)+json.dumps(value,ensure_ascii=False).replace("<","\\u003c")+m.group(3)
    return re.sub(r'(<script type="application/ld\+json">)(.*?)(</script>)',breadcrumb,html,flags=re.S)

def build_fx_pages(destination: Path, public_url: str):
    for prefix in ("", "id/"):
        for item in FX_PAGES:
            target = destination / prefix / "effects" / item["slug"] / "index.html"
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(bilingual_fx_page(item, public_url, bool(prefix)), encoding="utf-8")
