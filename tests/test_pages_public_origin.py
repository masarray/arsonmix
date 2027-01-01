"""Cloudflare / GitHub Pages dual-base contract without another CI lane."""
import os
import json
import re
from pathlib import Path
import sys
import unittest
from xml.etree import ElementTree as ET
from urllib.parse import urljoin

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from public_academy import academy_routes, load_articles, build_academy
from public_video_pages import video_routes, ANDROID, DESKTOP
from public_community import community_routes, load_community
from public_community_topics import validate_snapshot, topic_href
from pages_public_origin import (DEFAULT_PUBLIC_URL, OG_IMAGE, OG_URL,
                                 normalize_public_url, render_landing_metadata,
                                 sitemap_xml, robots_txt)

DIST = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else ROOT / "dist-pages"


class PagesPublicOriginTest(unittest.TestCase):
    def test_arsonlink_design_preview_bilingual_and_fast_images(self):
        from hashlib import sha256
        from public_academy import article_page, academy_images
        from public_locale import localize_copy
        media = ROOT / "site/media"
        manifest = json.loads((media / "arsonlink-design-provenance.json").read_text("utf-8"))
        self.assertTrue(manifest["designOnly"])
        self.assertFalse(manifest["releasedFeature"])
        self.assertFalse(manifest["actualWindowsScreenshot"])
        self.assertFalse(manifest["audioOrHardwareVerifiedByImage"])
        expected = {rec["file"] for rec in manifest["images"]}
        self.assertEqual(len(expected), 4)
        self.assertLessEqual(sum(rec["sizeBytes"] for rec in manifest["images"]), 200_000)
        for record in manifest["images"]:
            data = (media / record["file"]).read_bytes()
            self.assertEqual(len(data), record["sizeBytes"])
            self.assertEqual(sha256(data).hexdigest(), record["sha256"])
            self.assertEqual(data[:4], b"RIFF")
            self.assertEqual(data[8:12], b"WEBP")
        articles = load_articles()
        for base in (DEFAULT_PUBLIC_URL, "https://mix.example.org/"):
            for route, other, badge in (
                ("help/arsonlink/", "id/help/arsonlink/", "IN DEVELOPMENT"),
                ("id/help/arsonlink/", "help/arsonlink/", "DALAM PENGEMBANGAN")):
                with self.subTest(base=base, route=route):
                    article = articles[route]
                    self.assertTrue(article["designPreview"])
                    self.assertEqual(article["translation"], other)
                    self.assertEqual(set(academy_images()[route]), expected)
                    html = article_page(route, article, articles, base)
                    self.assertIn(badge, html)
                    self.assertIn('rel="canonical" href="' + base + route + '"', html)
                    self.assertIn('href="' + base + other + '"', html)
                    for name in expected:
                        self.assertIn('media/' + name, html)
                    self.assertEqual(html.count('class="screen-zoom"'), 4)
                    self.assertIn("application/ld+json", html)
                    self.assertNotIn('"@type": "HowTo"', html)
                    self.assertIn("<loc>" + base + route + "</loc>", sitemap_xml(base))
        original = (ROOT / "site/index.html").read_text("utf-8")
        self.assertIn('href="./help/arsonlink/"', original)
        self.assertIn("ArSonLink · Bantuan mixer online (dalam pengembangan)", localize_copy(original))

    def test_origin_sanitizer(self):
        self.assertEqual(normalize_public_url(None), DEFAULT_PUBLIC_URL)
        self.assertEqual(normalize_public_url("https://masarray.github.io/arsonmix"),
                         DEFAULT_PUBLIC_URL)
        self.assertEqual(normalize_public_url("https://mix.example.org"),
                         "https://mix.example.org/")
        for invalid in ("http://mix.example.org", "https://a.example/?x=1",
                        "https://user:a@mix.example.org/", "https://x.example:8443/",
                        "https://x.example/a/../b/", "https://x.example/#fragment"):
            with self.subTest(invalid=invalid):
                with self.assertRaises(ValueError):
                    normalize_public_url(invalid)

    def test_metadata_and_host_independent_links(self):
        original = (ROOT / "site/index.html").read_text(encoding="utf-8")
        self.assertIn(OG_IMAGE, original)
        self.assertIn(OG_URL, original)
        for base in (DEFAULT_PUBLIC_URL, "https://mix.example.org/"):
            with self.subTest(base=base):
                compiled = render_landing_metadata(original, base)
                self.assertIn('<link rel="canonical" href="' + base + '">', compiled)
                self.assertIn('<meta property="og:url" content="' + base + '">', compiled)
                self.assertIn('<meta property="og:image" content="' + base + 'media/console-overview.jpg">', compiled)
                self.assertIn("SoftwareApplication", compiled)
                self.assertIn("<title>ArSonMix — Free and Open-Source Digital Mixer</title>", compiled)
                metadata = json.loads(re.search(r'<script type="application/ld\+json">(.*?)</script>', compiled).group(1))
                self.assertEqual(metadata["operatingSystem"], "Windows, Linux, macOS")
                self.assertNotIn("for Windows", metadata["description"])
                for resource in ("./preview/", "./downloads.js", "./landing.css",
                                 "./release-catalog.json", "./media/console-overview.jpg"):
                    self.assertEqual(urljoin(base, resource), base + resource[2:])
                self.assertIn(base + "preview/", sitemap_xml(base))
                for fx in ("8d-sonku", "vocal-delay", "harmonice", "channel-eq",
                           "compressor", "graphic-eq31", "immersib", "guitar-fx"):
                    self.assertIn(base + "effects/" + fx + "/", sitemap_xml(base))
                self.assertIn(base + "sitemap.xml", robots_txt(base))
                root = ET.fromstring(sitemap_xml(base))
                ns = {"s": "http://www.sitemaps.org/schemas/sitemap/0.9",
                      "image": "http://www.google.com/schemas/sitemap-image/1.1"}
                pages = root.findall("s:url", ns)
                self.assertEqual(len(pages), 19 + len(academy_routes()) + len(video_routes()) + len(community_routes()))
                self.assertTrue(all(base + route in sitemap_xml(base) for route in academy_routes()))
                self.assertTrue(all(base + route in sitemap_xml(base) for route in community_routes()))
                images = {
                    u.find("s:loc", ns).text: [i.text for i in u.findall(
                        "image:image/image:loc", ns)] for u in pages
                }
                self.assertEqual(len(images[base]), 3)
                self.assertIn(base + "media/console-overview.jpg", images[base])
                self.assertEqual(len(images[base + "effects/immersib/"]), 6)
                self.assertEqual(len(images[base + "effects/guitar-fx/"]), 1)
                self.assertEqual(images[base + "preview/"], [])
                self.assertEqual(images[base + "learn/quick-start/"], [base + "media/console-overview.jpg"])
                self.assertEqual(len(set(images)), len(pages))

    def test_academy_content_and_distribution(self):
        from html.parser import HTMLParser
        from urllib.parse import urlsplit, unquote
        from tempfile import TemporaryDirectory
        from public_academy import FX_ROUTES, IMAGES, ANNOTATIONS, NATIVE_FX_GUIDES, FX_GUIDE_SLUGS, FACTORY_GUIDES, LEARNING_PATHS, lesson_position
        articles = load_articles()
        self.assertGreaterEqual(len(articles), 104)
        self.assertEqual(len(LEARNING_PATHS), 6)
        self.assertEqual(sum(len(p[-1]) for p in LEARNING_PATHS), 38)
        self.assertEqual(sum(lesson_position(p) is not None for p in articles), 76)
        for prefix in ("", "id/"):
            for route in ("guide/installation/", "guide/output-matrix/", "guide/external-output/", "help/routing-diagnostics/"):
                self.assertGreaterEqual(len(articles[prefix+route]["sections"]), 4)
            self.assertEqual(articles[prefix+"guide/factory-arson-comp/"]["image"], "factory-arsoncomp-full.png")
        self.assertGreaterEqual(sum(bool(a.get("practice")) for a in articles.values()), 54)
        self.assertEqual(sum(bool(a.get("lab")) for a in articles.values()), 22)
        for route,a in articles.items():
            if a.get("practice"):
                self.assertEqual(len(a["practice"]["steps"]), len(articles[a["translation"]]["practice"]["steps"]))
            if a.get("lab"):
                self.assertEqual(a["lab"], articles[a["translation"]]["lab"])
        manifest = json.loads((ROOT / "config/factoryfx-approved-releases.json").read_text("utf-8"))
        self.assertEqual(set(FACTORY_GUIDES), {p["productId"] for p in manifest["plugins"]})
        for slug in FACTORY_GUIDES:
            for prefix in ("", "id/"):
                guide = articles[prefix+"guide/factory-"+slug+"/"]
                self.assertGreaterEqual(len(guide["controls"]), 5)
                self.assertGreaterEqual(len(guide["sections"]), 4)
                self.assertTrue(guide["image"], "Missing FactoryFX visual reference")
        import re
        registry = (ROOT / "src/NativeBuiltInFx.h").read_text("utf-8")
        # The private Limiter candidate is not part of the public catalogue.
        # Exclude exactly its guarded entry only while public CMake defaults OFF;
        # production admission must restore full guide parity, not waive it.
        identities = set(re.findall(r"NativeBuiltInFx\{([\w:]+),", registry))
        cmake = (ROOT / "CMakeLists.txt").read_text("utf-8")
        candidate = "LimiterProcessor::catalogIdentity"
        private_flag = re.search(r'option\(ARMIX_NATIVE_LIMITER_CANDIDATE\s+"[^"]+"\s+OFF\)', cmake)
        field_config = re.search(
            r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
            r'\s*option\(ARMIX_NATIVE_LIMITER_CANDIDATE\s+"[^"]+"\s+ON\)'
            r'.*?else\(\)\s*\n'
            r'\s*option\(ARMIX_NATIVE_LIMITER_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
            cmake, re.S)
        if candidate in identities and private_flag:
            self.assertIsNotNone(field_config, "Integrated FIELD must include accepted Limiter")
            self.assertIn('FIELD requires native Limiter', field_config.group(0))
            guarded = re.findall(
                r"#if defined\(ARMIX_NATIVE_LIMITER_CANDIDATE\)\s*\n(.*?)\n#endif",
                registry, re.S)
            entries = [identity for block in guarded for identity in
                       re.findall(r"NativeBuiltInFx\{([\w:]+),", block)]
            self.assertEqual(entries, [candidate])
            self.assertNotIn(candidate, NATIVE_FX_GUIDES)
            identities.remove(candidate)
        # Both independently selectable Enhancer variants share the same
        # private FIELD admission flag. Public guide parity is required for
        # either once the flag's public default is no longer OFF.
        enhancers = ["EnhancerProcessor::catalogIdentity", "EnhancerV2Processor::catalogIdentity"]
        enhancer_private = re.search(r'option\(ARMIX_NATIVE_ENHANCER_CANDIDATE\s+"[^"]+"\s+OFF\)', cmake)
        if enhancer_private:
            self.assertTrue(set(enhancers).issubset(identities))
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_ENHANCER_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_ENHANCER_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config, "Integrated FIELD must include both Enhancer variants")
            self.assertIn("FIELD requires Enhancer candidate", field_config.group(0))
            guarded = re.findall(r"#if defined\(ARMIX_NATIVE_ENHANCER_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            entries = [identity for block in guarded for identity in re.findall(r"NativeBuiltInFx\{([\w:]+),", block)]
            self.assertEqual(entries, enhancers)
            for enhancer in enhancers:
                self.assertEqual(len(re.findall(r"NativeBuiltInFx\{" + enhancer + r",", registry)), 1)
                self.assertNotIn(enhancer, NATIVE_FX_GUIDES)
                identities.remove(enhancer)
        # KeyControl is likewise PRIVATE FIELD only. Do not silently
        # weaken guide coverage for a publicly admitted native processor.
        keycontrol = "KeyControlProcessor::catalogIdentity"
        key_private = re.search(r'option\(ARMIX_NATIVE_KEYCONTROL_CANDIDATE\s+"[^"]+"\s+OFF\)', cmake)
        if keycontrol in identities and key_private:
            guarded = re.findall(r"#if defined\(ARMIX_NATIVE_KEYCONTROL_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            entries = [identity for block in guarded for identity in re.findall(r"NativeBuiltInFx\{([\w:]+),", block)]
            self.assertEqual(entries, [keycontrol])
            self.assertNotIn(keycontrol, NATIVE_FX_GUIDES)
            identities.remove(keycontrol)
        # Harmony V2 is an independent, private FIELD candidate, not Harmonice.
        # Only a proven guarded entry with public default OFF may be excluded;
        # promotion requires a real bilingual guide and catalogue parity.
        harmony_v2 = "arsonmix::harmony_v2::HarmonyV2Processor::catalogIdentity"
        harmony_private = re.search(r'option\(ARMIX_NATIVE_HARMONY_V2_CANDIDATE\s+"[^"]+"\s+OFF\)', cmake)
        if harmony_v2 in identities and harmony_private:
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_HARMONY_V2_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_HARMONY_V2_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config)
            self.assertIn("FIELD requires Harmony V2 candidate", field_config.group(0))
            self.assertIn("add_compile_definitions(ARMIX_NATIVE_HARMONY_V2_CANDIDATE=1)", cmake)
            guarded = re.search(
                r"#if defined\(ARMIX_NATIVE_HARMONY_V2_CANDIDATE\)\s*\n"
                r"(\s*NativeBuiltInFx\{.*?prepareNativeBuiltInFx<arsonmix::harmony_v2::HarmonyV2Processor>\},)\s*\n#endif",
                registry, re.S)
            self.assertIsNotNone(guarded)
            self.assertEqual(re.findall(r"NativeBuiltInFx\{([\w:]+),", guarded.group(1)), [harmony_v2])
            self.assertNotIn(harmony_v2, NATIVE_FX_GUIDES)
            identities.remove(harmony_v2)
        guard = re.search(
            r'^elseif\(ARMIX_RELEASE_TAG\)\s*\n(?:\s*#[^\n]*\n)*'
            r'\s*if\(([A-Z0-9_]+(?:\s+OR\s+[A-Z0-9_]+)*)\)\s*\n'
            r'\s*message\(FATAL_ERROR\s+"[^"]+"\)', cmake, re.M)
        self.assertIsNotNone(guard, "tagged non-M9 builds need a fail-closed FX admission guard")
        self.assertTrue({"ARMIX_NATIVE_ANTIVALS_CANDIDATE", "ARMIX_NATIVE_RAPPSON_CANDIDATE",
                         "ARMIX_NATIVE_HARMONY_V2_CANDIDATE", "ARMIX_SONKU_NATIVE_GUI_PILOT"}
                        .issubset(set(re.split(r"\s+OR\s+", guard.group(1)))))
        # AntiVals is an explicit owner-qualification candidate. Keep exact
        # public guide parity once admitted; a guarded, default-OFF entry is
        # excluded only while tagged builds still reject the candidate.
        antival = "AntiValsProcessor::catalogIdentity"
        antival_private = re.search(
            r'^option\(ARMIX_NATIVE_ANTIVALS_CANDIDATE\s+"[^"]+"\s+OFF\)\s*$',
            cmake, re.M)
        if antival in identities and antival_private:
            guarded = re.findall(
                r"#if defined\(ARMIX_NATIVE_ANTIVALS_CANDIDATE\)\s*\n(.*?)\n#endif",
                registry, re.S)
            entries = [identity for block in guarded for identity in
                       re.findall(r"NativeBuiltInFx\{([\w:]+),", block)]
            self.assertEqual(entries, [antival])
            self.assertEqual(len(re.findall(r"NativeBuiltInFx\{AntiValsProcessor::catalogIdentity,", registry)), 1)
            self.assertNotIn(antival, NATIVE_FX_GUIDES)
            identities.remove(antival)
        rappson = "RappSonProcessor::catalogIdentity"
        rappson_flag = "ARMIX_NATIVE_RAPPSON_CANDIDATE"
        if rappson in identities and re.search(
                r'option\(' + rappson_flag + r'\s+"[^"]+"\s+OFF\)', cmake):
            rappson_entries = re.findall(
                r"#if defined\(" + rappson_flag + r"\)\s*\n(.*?)\n#endif", registry, re.S)
            self.assertEqual([identity for block in rappson_entries for identity in
                              re.findall(r"NativeBuiltInFx\{([\w:]+),", block)], [rappson])
            m9 = (ROOT / "cmake/M9BetaQualification.cmake").read_text("utf-8")
            m9_on = re.search(r"set\(ARMIX_M9_BETA_REQUIRED_ON([^)]*)\)", m9)
            self.assertIsNotNone(m9_on)
            self.assertNotIn(rappson_flag, m9_on.group(1).split())
            self.assertNotIn(rappson, NATIVE_FX_GUIDES)
            identities.remove(rappson)
        # OPTIC is private FIELD only. Exclusion is legal only when the
        # actual guarded descriptor and release exclusion remain intact.
        optic = "OpticProcessor::catalogIdentity"
        optic_flag = "ARMIX_NATIVE_OPTIC_CANDIDATE"
        if optic in identities and re.search(
                r'option\(' + optic_flag + r'\s+"[^"]+"\s+OFF\)', cmake):
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_OPTIC_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_OPTIC_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config)
            self.assertIn("FIELD requires OPTIC native candidate", field_config.group(0))
            self.assertIn("add_compile_definitions(ARMIX_NATIVE_OPTIC_CANDIDATE=1)", cmake)
            self.assertRegex(cmake, r'if\(ARMIX_NATIVE_OPTIC_CANDIDATE AND \(ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC\)\)\s*\n\s*message\(FATAL_ERROR')
            entries = re.findall(r"#if defined\(ARMIX_NATIVE_OPTIC_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            self.assertEqual([identity for block in entries for identity in
                              re.findall(r"NativeBuiltInFx\{([\w:]+),", block)], [optic])
            self.assertNotIn(optic, NATIVE_FX_GUIDES)
            identities.remove(optic)
        # Multiband is additionally admitted by the versioned Native Beta.7 profile,
        # not by the currently published WebView release or its public guide.
        # Keep the exception conditional on real build/registry/release guards.
        multiband = "MultibandProcessor::catalogIdentity"
        multiband_flag = "ARMIX_NATIVE_MULTIBAND_CANDIDATE"
        if multiband in identities and re.search(
                r'option\(' + multiband_flag + r'\s+"[^"]+"\s+OFF\)', cmake):
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_MULTIBAND_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_MULTIBAND_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config)
            self.assertIn("FIELD requires Multiband V4.1 native candidate", field_config.group(0))
            self.assertIn("target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_MULTIBAND_CANDIDATE=1)", cmake)
            # Preserve WebView release exclusions; only the exact Native profile
            # or an existing private FIELD path may enable the feature.
            self.assertRegex(cmake,
                r'if\(ARMIX_NATIVE_MULTIBAND_CANDIDATE AND\s*'
                r'NOT \(ARMIX_NATIVE_WEBVIEW_FREE AND\s*'
                r'\(ARMIX_NATIVE_WINDOWS_RC OR ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG\)\) AND\s*'
                r'\(ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC OR\s*'
                r'\(\(ARMIX_NATIVE_MIXER_PILOT OR ARMIX_NATIVE_MIXER_PRIMARY\) AND\s*'
                r'NOT \(ARMIX_NATIVE_WEBVIEW_FREE AND "\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\)\)\)'
                r'\s*\n\s*message\(FATAL_ERROR')
            entries = re.findall(r"#if defined\(ARMIX_NATIVE_MULTIBAND_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            self.assertEqual([identity for block in entries for identity in
                              re.findall(r"NativeBuiltInFx\{([\w:]+),", block)], [multiband])
            self.assertNotIn(multiband, NATIVE_FX_GUIDES)
            identities.remove(multiband)
        # FLUX private FIELD: a public default ON or unguarded entry must
        # fail catalogue parity, not acquire a blanket documentation exemption.
        bender = "BenderProcessor::catalogIdentity"
        bender_flag = "ARMIX_NATIVE_BENDER_CANDIDATE"
        if bender in identities and re.search(
                r'option\(' + bender_flag + r'\s+"[^"]+"\s+OFF\)', cmake):
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_BENDER_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_BENDER_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config)
            self.assertIn("FIELD requires FLUX native candidate", field_config.group(0))
            self.assertRegex(cmake,
                r'elseif\(ARMIX_NATIVE_BENDER_CANDIDATE AND\s*'
                r'\(\(ARMIX_RELEASE_TAG AND NOT ARMIX_RELEASE_TAG STREQUAL ARMIX_NATIVE_WINDOWS_PUBLIC_TAG\) OR\s*'
                r'ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC\)\)\s*'
                r'message\(FATAL_ERROR')
            public_profile = (ROOT / "cmake/NativeWindowsPublicProfile.cmake").read_text(encoding="utf-8")
            self.assertIn('set(ARMIX_NATIVE_WINDOWS_PUBLIC_TAG "v0.5.0-beta.7")', public_profile)
            guarded = re.findall(r"#if defined\(ARMIX_NATIVE_BENDER_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            entries = [identity for block in guarded for identity in
                       re.findall(r"NativeBuiltInFx\{([\w:]+),", block)]
            self.assertEqual(entries, [bender])
            self.assertEqual(len(re.findall(r"NativeBuiltInFx\{BenderProcessor::catalogIdentity,", registry)), 1)
            self.assertNotIn(bender, NATIVE_FX_GUIDES)
            identities.remove(bender)
        dynamic_eq = "DynamicEqProcessor::catalogIdentity"
        dynamic_eq_flag = "ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE"
        if dynamic_eq in identities and re.search(
                r'option\(' + dynamic_eq_flag + r'\s+"[^"]+"\s+OFF\)', cmake):
            field_config = re.search(
                r'if\("\$ENV\{FIELD_PREVIEW\}" STREQUAL "true"\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE\s+"[^"]+"\s+ON\)'
                r'.*?else\(\)\s*\n'
                r'\s*option\(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE\s+"[^"]+"\s+OFF\)\s*\nendif\(\)',
                cmake, re.S)
            self.assertIsNotNone(field_config)
            self.assertIn("FIELD requires native Dynamic EQ", field_config.group(0))
            self.assertIn("target_compile_definitions(ARMixConsole PRIVATE ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE=1)", cmake)
            self.assertRegex(cmake, r'if\(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE AND \(ARMIX_RELEASE_TAG OR ARMIX_M9_BETA_QUALIFICATION OR ARMIX_M9_PRIVATE_RC\)\)\s*\n\s*message\(FATAL_ERROR')
            entries = re.findall(r"#if defined\(ARMIX_NATIVE_DYNAMIC_EQ_CANDIDATE\)\s*\n(.*?)\n#endif", registry, re.S)
            self.assertEqual([identity for block in entries for identity in
                              re.findall(r"NativeBuiltInFx\{([\w:]+),", block)], [dynamic_eq])
            self.assertNotIn(dynamic_eq, NATIVE_FX_GUIDES)
            identities.remove(dynamic_eq)
        self.assertEqual(identities, set(NATIVE_FX_GUIDES))
        self.assertEqual(len(FX_GUIDE_SLUGS), 14)
        for slug in FX_GUIDE_SLUGS:
            for prefix in ("", "id/"):
                guide = articles[prefix+"guide/fx-"+slug+"/"]
                self.assertGreaterEqual(len(guide["sections"]), 4)
                self.assertGreaterEqual(len(guide["controls"]), 5)
                self.assertTrue(guide["image"], "Missing editor visual reference: "+prefix+slug)
        self.assertGreaterEqual(sum(bool(a.get('flow_checks')) for a in articles.values()), 14)
        self.assertTrue(all(a['translation'] for a in articles.values()))
        for effect_route in FX_ROUTES:
            slug = effect_route.strip("/").split("/")[-1]
            for prefix in ("", "id/"):
                route = prefix + "guide/fx-" + slug + "/"
                self.assertIn(route, articles)
                self.assertGreaterEqual(len(articles[route]["sections"]), 4)
                self.assertIn(effect_route, articles[route]["related"])
                self.assertGreaterEqual(len(articles[route]["controls"]), 5)
                self.assertTrue(articles[route]["image"])
                other = articles[articles[route]["translation"]]
                self.assertEqual([c["label"] for c in articles[route]["controls"]],
                                 [c["label"] for c in other["controls"]])
        self.assertEqual(len(academy_routes()), len(set(academy_routes())))
        self.assertTrue(all(a["image"] or a["flow"] or a.get("branches") or a["path"].endswith("/glossary/") for a in articles.values()))
        class Scan(HTMLParser):
            def __init__(self):
                super().__init__()
                self.links = []
                self.ids = set()
                self.h1 = 0
                self.canon = []
                self.alternate = {}
            def handle_starttag(self, tag, attrs):
                a = dict(attrs)
                if "id" in a:
                    self.ids.add(a["id"])
                if tag == "h1":
                    self.h1 += 1
                if tag == "a" and "href" in a:
                    self.links.append(a["href"])
                if tag == "link" and a.get("rel") == "canonical":
                    self.canon.append(a["href"])
                if tag == "link" and a.get("rel") == "alternate":
                    self.alternate[a["hreflang"]] = a["href"]
        for base in (DEFAULT_PUBLIC_URL, "https://mix.example.org/"):
            with TemporaryDirectory() as folder:
                out = Path(folder)
                build_academy(out, base)
                parsed = {}
                for route in academy_routes():
                    path = out / route / "index.html"
                    self.assertTrue(path.is_file(), route)
                    scan = Scan()
                    html = path.read_text("utf-8")
                    scan.feed(html)
                    if route in articles and articles[route].get("controls"):
                        self.assertIn('id="control-reference"', html)
                        self.assertIn('href="#control-reference"', html)
                        from html import escape
                        for control in articles[route]["controls"]:
                            self.assertIn(escape(control["label"]), html)
                    if route in articles and articles[route].get("flow_checks"):
                        self.assertIn('class="flow-lab"', html)
                        self.assertEqual(html.count("<details>"), len(articles[route]["flow_checks"]))
                    if route in articles and articles[route]["image"]:
                        self.assertIn('class="screen-zoom"', html)
                        self.assertIn("media/" + articles[route]["image"], html)
                        if articles[route]["image"] in ANNOTATIONS:
                            self.assertIn('class="screen-markers"', html)
                            self.assertIn('class="screen-legend"', html)
                    if route in articles and articles[route].get("branches"):
                        self.assertEqual(html.count('class="signal-branch"'), 2)
                    self.assertEqual(html.count('id="academy-search"'), 1)
                    self.assertEqual(html.count('id="query"'), 1)
                    self.assertIn('data-index=', html)
                    if route in ("learn/", "id/learn/"):
                        self.assertEqual(html.count('class="visual-lesson"'), 3)
                        self.assertEqual(html.count('class="path-item"'), 6)
                    elif route in articles:
                        self.assertIn('class="mobile-toc"', html)
                        position = lesson_position(route)
                        if position:
                            self.assertIn('class="lesson-nav"', html)
                            self.assertEqual('rel="next"' in html, position[-1]+1 < len(position[-2]))
                            self.assertEqual('rel="prev"' in html, position[-1] > 0)
                    if route in ("guide/", "id/guide/", "effects/", "id/effects/"):
                        self.assertEqual(html.count('class="visual-lesson"'),
                                         len(FX_GUIDE_SLUGS) + len(FACTORY_GUIDES))
                        self.assertIn('class="fx-jump"', html)
                        self.assertIn('id="fx-factory"', html)
                        factory_cards = html.split('id="fx-factory"', 1)[1].split('</section>', 1)[0]
                        self.assertNotIn('factory-arson-eq/', factory_cards)
                    if route in ("guide/", "id/guide/"):
                        self.assertLess(html.index('id="mixer-guide"'), html.index('id="fx-library"'))
                    if route in articles and articles[route].get("practice"):
                        self.assertIn('id="practice"', html)
                        self.assertIn('href="#practice"', html)
                        self.assertIn("academy-practice.css", html)
                    else:
                        self.assertNotIn("academy-practice.css", html)
                    if route in articles and articles[route].get("lab"):
                        self.assertIn('id="learning-lab"', html)
                        self.assertIn('class="lab-interactive" hidden', html)
                        self.assertIn("academy-lab.js", html)
                    else:
                        self.assertNotIn("academy-lab.js", html)
                    parsed[route] = scan
                    self.assertEqual(scan.h1, 1, route)
                    self.assertEqual(scan.canon, [base + route])
                    if route in articles and articles[route]["translation"]:
                        other = articles[route]["translation"]
                        self.assertEqual(set(scan.alternate.values()), {base+route, base+other})
                for route, scan in parsed.items():
                    for href in scan.links:
                        if href == "https://www.youtube.com/watch?v=mFzR9xBzuao":
                            self.assertIn(route, ("learn/","id/learn/"))
                            continue
                        config = load_community()
                        if config and href in {
                                config["origin"] + "/new-topic?category_id=" + str(config["categories"]["help"]["id"]),
                                config["origin"] + "/new-topic?category_id=" + str(config["categories"]["feedback"]["id"]) + "&jenis=Laporan%20masalah",
                                config["origin"] + "/new-topic?category_id=" + str(config["categories"]["feedback"]["id"]) + "&jenis=Usulan%20fitur"}:
                            self.assertTrue(route in ("learn/", "id/learn/") or
                                            route.startswith(("help/", "id/help/")), (route,href))
                            continue
                        dest = urlsplit(urljoin(base+route,href))
                        self.assertTrue(dest.geturl().startswith(base), (route,href))
                        target = unquote(dest.path[len(urlsplit(base).path):])
                        self.assertIn(target, set(parsed) | FX_ROUTES | {"id/"+p for p in FX_ROUTES} | {"","id/","preview/","LICENSE.txt"} | {"media/"+name for name in IMAGES} | {p+"practice.txt" for p,a in articles.items() if a.get("practice")} | {"academy-media/"+k+"-"+s+".wav" for k in ("compression","expansion","echo","native-compression","native-expansion","native-echo") for s in ("dry","wet")} | {"academy-media/native-provenance.json", "academy-media/first-mix-walkthrough.webm","academy-media/wire-practice.webm","academy-media/first-mix.smix","academy-media/vocal-compressor.smix"}, (route,href))
                        if target in parsed and dest.fragment:
                            self.assertIn(dest.fragment, parsed[target].ids, (route,href))
                for prefix in ("","id/"):
                    index = out / prefix / "academy-search.json"
                    rows = json.loads(index.read_text("utf-8"))
                    self.assertLess(index.stat().st_size, 100_000)
                    expected = {p for p in articles if p.startswith("id/") == bool(prefix)}
                    expected |= {prefix+p for p in FX_ROUTES}
                    self.assertEqual({r["path"] for r in rows},expected)
                    self.assertTrue(all(r["text"] for r in rows))
                    for row in rows:
                        if row["path"] in articles:
                            for control in articles[row["path"]].get("controls", []):
                                self.assertIn(control["label"], row["text"])
                            for check in articles[row["path"]].get("flow_checks", []):
                                self.assertIn(check, row["text"])
                self.assertLess(sum((out/n).stat().st_size for n in ("academy.css","academy.js")),28_000)
                self.assertLess(sum((out/n).stat().st_size for n in ("academy-practice.css","academy-lab.js")),18_000)
                from academy_native_media import verify_media
                self.assertEqual(len(verify_media()), 10)
                for name in ("first-mix.smix","vocal-compressor.smix"):
                    self.assertTrue((out/"academy-media"/name).is_file())
                for lang in ("en","id"):
                    self.assertTrue((out/"academy-media"/("first-mix-"+lang+".vtt")).read_text("utf-8").startswith("WEBVTT\n"))
                    self.assertTrue((out/"academy-media"/("wire-practice-"+lang+".vtt")).read_text("utf-8").startswith("WEBVTT\n"))
                for prefix in ("","id/"):
                    self.assertIn("academy-editor-reverb-sis-return.jpg",(out/prefix/"guide/fx-reverb-sis-return/index.html").read_text("utf-8"))
                    self.assertIn("academy-editor-vocal-delay-return.jpg",(out/prefix/"guide/fx-vocal-delay-return/index.html").read_text("utf-8"))
                    self.assertIn("wire-practice.webm",(out/prefix/"guide/wire-routing/index.html").read_text("utf-8"))
                    self.assertIn("v0.5.0-alpha.33",(out/prefix/"learn/quick-start/index.html").read_text("utf-8"))
                self.assertTrue((out/"academy-media/native-provenance.json").is_file())
                import wave
                for key in ("compression","expansion","echo"):
                    for side in ("dry","wet"):
                        with wave.open(str(out/"academy-media"/(key+"-"+side+".wav"))) as f:
                            self.assertEqual((f.getnchannels(),f.getframerate(),f.getnframes()),(1,24000,72000))
                    self.assertNotEqual((out/"academy-media"/(key+"-dry.wav")).read_bytes(),(out/"academy-media"/(key+"-wet.wav")).read_bytes())
        for route in academy_routes():
            self.assertTrue((DIST/route/"index.html").is_file(), route)
        self.assertIn('href="./learn/"',(DIST/"index.html").read_text("utf-8"))

    def test_public_community_distribution(self):
        config = load_community()
        base = normalize_public_url(os.environ.get("ARSONMIX_PUBLIC_URL"))
        for prefix in ("", "id/"):
            home = (DIST / prefix / "index.html").read_text("utf-8")
            route = prefix + "community/"
            target = DIST / route / "index.html"
            if config is None:
                self.assertFalse(target.exists())
                self.assertNotIn('href="./community/"', home)
                continue
            self.assertIn('href="./community/"', home)
            self.assertIn('href="' + base + route + '"', target.read_text("utf-8"))
            html = target.read_text("utf-8")
            self.assertEqual(html.count("<h1>"), 1)
            self.assertIn('hreflang="en"', html)
            self.assertIn('hreflang="id"', html)
            self.assertNotIn("noindex", html)
            snapshot = validate_snapshot(json.loads((DIST / "community-topics.json").read_text("utf-8")), config)
            self.assertNotIn("<iframe ", html)  # official list opens only on explicit toggle
            self.assertIn(config["origin"] + "/latest.rss", html)
            self.assertIn('id="community-topics"', home)
            self.assertNotIn("github.com/masarray/arsonmix/issues", home)
            report = config["origin"] + "/new-topic?category_id=" + str(config["categories"]["feedback"]["id"])
            for jenis in ("Laporan%20masalah", "Usulan%20fitur"):
                href = report + "&amp;jenis=" + jenis
                self.assertEqual(home.count('href="' + href + '"'), 1)
                self.assertIn('href="' + href + '"', (DIST / prefix / "help/index.html").read_text("utf-8"))
            self.assertIn(config["origin"] + "/c/" + config["categories"]["feedback"]["slug"] + "/" + str(config["categories"]["feedback"]["id"]), home)
            for topic in snapshot["topics"]:
                self.assertIn(topic_href(config, topic), html)
            for topic in snapshot["topics"][:3]:
                self.assertIn(topic_href(config, topic), home)
            if config["topicsEmbed"] and snapshot["topics"]:
                self.assertEqual(html.count("<script"), 1)
                self.assertIn("community-live.js", html)
                self.assertIn("data-community-embed", html)
            else:
                self.assertNotIn("<script", html)
            for category in config["categories"].values():
                self.assertIn(config["origin"] + "/c/" + category["slug"] + "/" + str(category["id"]), html)
            if not config["topicsEmbed"]:
                self.assertNotIn("<iframe ", html)
                self.assertIn("frame-src 'none'", html)
            self.assertIn("<loc>" + base + route + "</loc>", sitemap_xml(base))

    def test_video_tutorial_library_and_android_watch(self):
        for base in (DEFAULT_PUBLIC_URL, "https://mix.example.org/"):
            for route in video_routes():
                self.assertIn("<loc>" + base + route + "</loc>", sitemap_xml(base))
        base = normalize_public_url(os.environ.get("ARSONMIX_PUBLIC_URL"))
        for route in video_routes():
            html = (DIST / route / "index.html").read_text("utf-8")
            self.assertIn('href="' + base + route + '"', html)
            self.assertEqual(html.count("<h1>"), 1)
            self.assertIn('hreflang="id"', html)
            self.assertIn('hreflang="en"', html)
            self.assertNotIn("noindex", html)
            if route.endswith("android/"):
                self.assertIn("youtube-nocookie.com/embed/" + ANDROID[0], html)
                self.assertIn("youtube.com/watch?v=" + ANDROID[0], html)
                self.assertEqual(html.count("<iframe "), 1)
                self.assertIn('"uploadDate": "2026-12-13"', html)
                self.assertNotIn("autoplay", html)
            else:
                self.assertNotIn("<iframe ", html)
                for video in DESKTOP:
                    self.assertIn("youtube.com/watch?v=" + video[0], html)
                self.assertIn('href="./android/"', html)
        for prefix in ("", "id/"):
            html = (DIST / prefix / "index.html").read_text("utf-8")
            self.assertIn('href="./tutorials/"', html)
            self.assertIn('href="./tutorials/android/"', html)
            self.assertEqual(html.count('data-platform="'), 3)
            self.assertIn('id="android-mixer"', html)

    def test_actual_distribution(self):
        base = normalize_public_url(os.environ.get("ARSONMIX_PUBLIC_URL"))
        self.assertTrue((DIST / "index.html").is_file(), "Build dist-pages first")
        html = (DIST / "index.html").read_text(encoding="utf-8")
        self.assertIn('<link rel="canonical" href="' + base + '">', html)
        self.assertIn('<meta property="og:url" content="' + base + '">', html)
        self.assertIn('<meta property="og:image" content="' + base + 'media/console-overview.jpg">', html)
        self.assertEqual((DIST / "sitemap.xml").read_text(encoding="utf-8"), sitemap_xml(base))
        self.assertEqual((DIST / "robots.txt").read_text(encoding="utf-8"), robots_txt(base))
        localized = (DIST / "id/index.html").read_text("utf-8")
        self.assertIn('<html lang="id">', localized)
        self.assertIn('href="../?lang=en"', localized)
        self.assertIn('src="../downloads.js"', localized)
        self.assertIn('href="./learn/"', localized)
        self.assertIn('rel="canonical" href="' + base + 'id/">', localized)
        self.assertTrue((DIST / "locale.js").is_file())
        for slug in ("8d-sonku", "vocal-delay", "harmonice", "channel-eq", "compressor", "graphic-eq31", "immersib", "guitar-fx"):
            route = "id/effects/" + slug + "/"
            detail = (DIST / route / "index.html").read_text("utf-8")
            self.assertIn('<html lang="id">', detail)
            self.assertIn('rel="canonical" href="' + base + route + '">', detail)
            self.assertIn('href="../../../effects/' + slug + '/"', detail)
            self.assertIn('href="../../guide/fx-' + slug + '/"', detail)
        self.assertTrue((DIST / "preview/index.html").is_file())
        self.assertTrue((DIST / "effects/immersib/index.html").is_file())
        self.assertTrue((DIST / "effects/guitar-fx/index.html").is_file())
        for name in ("./preview/", "./downloads.js", "./landing.css"):
            self.assertIn(name, html)
        self.assertNotIn('href="/preview/"', html)
        self.assertNotIn('href="/arsonmix/preview/"', html)


if __name__ == "__main__":
    unittest.main(argv=[sys.argv[0]])
