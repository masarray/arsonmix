"""Community configuration, localized actual-topic and safe lazy embed contracts."""
from html.parser import HTMLParser
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
import unittest
import sys
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from public_community import (validate_community, document, community_routes, decorate_home,
                              build_community, ROUTES, community_support_block, feedback_href)
from pages_public_origin import sitemap_xml, render_landing_metadata
from public_locale import localize_copy, publish_home_locale

BASE = "https://masarray.github.io/arsonmix/"
LIVE = {"origin": "https://unit-test-fixture.discourse.group",
        "categories": {"help": {"slug": "help", "id": 10}, "presets": {"slug": "presets", "id": 11},
                       "tutorials": {"slug": "tutorials", "id": 12}, "feedback": {"slug": "feedback", "id": 13}},
        "topicsEmbed": True, "welcomeTopic": {"slug": "welcome", "id": 20}}
SNAP = {"schemaVersion": 1, "origin": LIVE["origin"], "checkedDate": "2026-12-23",
        "topics": [{"id":20,"title":"Help","category":"welcome","date":"2026-12-22"}]}

class FeedbackLinks(HTMLParser):
    def __init__(self):
        super().__init__()
        self.links = []

    def handle_starttag(self, tag, attrs):
        if tag == "a":
            self.links.append(dict(attrs).get("href"))


def feedback_links(html):
    parser = FeedbackLinks()
    parser.feed(html)
    return [href for href in parser.links if href and "/new-topic?category_id=13" in href]


class CommunityTest(unittest.TestCase):
    def test_distinct_native_feedback_prefills(self):
        composer = LIVE["origin"] + "/new-topic?category_id=13"
        expected = [composer + "&jenis=Laporan%20masalah", composer + "&jenis=Usulan%20fitur"]
        self.assertEqual(feedback_href(LIVE), composer)
        self.assertEqual(feedback_href(LIVE, "report"), expected[0])
        self.assertEqual(feedback_href(LIVE, "suggestion"), expected[1])
        with self.assertRaises(KeyError):
            feedback_href(LIVE, "unverified")
        with patch("public_community.load_community", return_value=LIVE):
            for id_lang in (False, True):
                block = community_support_block(id_lang)
                self.assertEqual(feedback_links(block), expected)
                self.assertEqual(block.count("&amp;jenis="), 2)
                self.assertNotIn("&jenis=", block)
        with patch("public_community.load_community", return_value=None):
            self.assertEqual(community_support_block(True), "")

    def test_closed_by_default(self):
        self.assertIsNone(validate_community({"origin":None,"categories":{},"topicsEmbed":False,"welcomeTopic":None}))
        with patch("public_community.load_community", return_value=None):
            self.assertEqual(community_routes(), ())
            self.assertEqual(decorate_home("unchanged"), "unchanged")
            with TemporaryDirectory() as tmp:
                stale = Path(tmp) / "community"
                stale.mkdir()
                (stale / "index.html").write_text("old")
                build_community(tmp, BASE)
                self.assertFalse((stale / "index.html").exists())

    def test_configuration_rejects_untrusted_hosts(self):
        for value in ("http://unit-test-fixture.discourse.group",
                      "https://unit-test-fixture.discourse.group.evil.example",
                      "https://evil.example", "https://a.discourse.group:444",
                      "https://u@a.discourse.group", "https://a.discourse.group/?x=1",
                      "https://a.discourse.group/evil", "https://a.discourse.group#x",
                      "https://a.discourse.group\\evil", None):
            with self.subTest(value=value), self.assertRaises(ValueError):
                validate_community(dict(LIVE, origin=value))
        for ids in ({}, dict(LIVE["categories"], help=True), dict(LIVE["categories"], help={"slug":"help","id":11}), dict(LIVE["categories"],help={"slug":"../bad","id":10})):
            with self.assertRaises(ValueError):
                validate_community(dict(LIVE, categories=ids))

    def test_welcome_topic_rejects_untrusted_routes(self):
        for invalid in (None, {"slug":"../escape","id":20}, {"slug":"welcome","id":0}):
            with self.assertRaises(ValueError):
                validate_community(dict(LIVE, welcomeTopic=invalid))

    def test_bilingual_page_and_safe_lazy_topic_frame(self):
        for base in (BASE, "https://mix.example.com/"):
            for lang, route in (("en","community/"),("id","id/community/")):
                with self.subTest(base=base, lang=lang):
                    html = document(base, lang, validate_community(LIVE), SNAP)
                    self.assertIn(f'<html lang="{lang}">',html)
                    self.assertIn(f'href="{base}{route}"',html)
                    self.assertIn(f'href="{base}id/community/"',html)
                    self.assertIn('data-community-embed="',html)
                    self.assertIn("topic_ids=20",html)
                    self.assertIn("community-live.js",html)
                    self.assertIn("Help</strong>",html)
                    self.assertIn('frame-src https://unit-test-fixture.discourse.group',html)
                    self.assertIn('/new-topic?category_id=10',html)
                    self.assertIn('/c/help/10',html)
                    self.assertIn('/t/welcome/20',html)
                    self.assertIn('type="application/rss+xml"',html)
                    self.assertNotIn("<iframe ",html)
                    self.assertEqual(html.count("<script"),1)
                    self.assertIn("script-src 'self'",html)
                    self.assertNotIn("api_key",html)
                    self.assertNotIn("noindex",html)
        js=(ROOT/"site/community-live.js").read_text("utf-8")
        self.assertIn("no-referrer-when-downgrade",js)
        self.assertIn("allow-top-navigation-by-user-activation",js)
        self.assertIn('url.hostname === "masarray.github.io"',js)
        self.assertIn('url.hostname === "arsonmix.pages.dev"',js)
        self.assertIn('section.addEventListener("toggle"',js)

    def test_optional_embed_and_preview(self):
        html = document(BASE, "id", dict(LIVE, topicsEmbed=False), SNAP)
        self.assertNotIn("<iframe",html)
        self.assertNotIn("data-community-embed",html)
        self.assertIn("Help</strong>",html)
        self.assertIn("/latest",html)
        preview = document(BASE,"id",None)
        self.assertIn("noindex,nofollow",preview)
        self.assertNotIn("discourse.group",preview)
        self.assertNotIn("<iframe",preview)
        self.assertNotIn("new-topic",preview)

    def test_activation_in_both_sites_and_sitemap(self):
        home = (ROOT/"site/index.html").read_text("utf-8")
        with (patch("public_community.load_community", return_value=LIVE),
              patch("public_community.load_public_topics", return_value=SNAP)):
            html = decorate_home(home,SNAP)
            self.assertIn('<a href="./community/">Community</a>',html)
            self.assertIn("Join the community",html)
            localized = localize_copy(html)
            self.assertIn('href="./community/">Komunitas</a>',localized)
            self.assertIn("Gabung komunitas",localized)
            self.assertNotIn("github.com/masarray/arsonmix/issues",html)
            expected = [LIVE["origin"] + "/new-topic?category_id=13&jenis=Laporan%20masalah",
                        LIVE["origin"] + "/new-topic?category_id=13&jenis=Usulan%20fitur"]
            self.assertEqual(feedback_links(html), expected)
            self.assertEqual(feedback_links(localized), expected)
            self.assertEqual(html.count("&amp;jenis="), 2)
            self.assertNotIn("&jenis=", html)
            self.assertIn(LIVE["origin"] + "/c/feedback/13", html)
            self.assertIn("Laporkan masalah",localized)
            self.assertIn("Usulkan fitur",localized)
            self.assertIn("Help</strong>",html)
            self.assertIn(LIVE["origin"]+"/new-topic?category_id=13",community_support_block(True))
            self.assertIn(LIVE["origin"]+"/new-topic?category_id=10",community_support_block(True))
            self.assertEqual(community_routes(),ROUTES)
            self.assertIn(BASE+"id/community/",sitemap_xml(BASE))
            self.assertIn(BASE+"community/",sitemap_xml(BASE))
            with TemporaryDirectory() as tmp:
                root=Path(tmp)
                (root/"index.html").write_text(render_landing_metadata(home,BASE))
                build_community(root,BASE)
                self.assertTrue((root/"community/index.html").exists())
                self.assertTrue((root/"id/community/index.html").exists())
                self.assertTrue((root/"community.css").exists())
                self.assertTrue((root/"community-live.js").exists())
                publish_home_locale(root)
                id_home=(root/"id/index.html").read_text("utf-8")
                self.assertIn("Diskusi komunitas",id_home)
                self.assertIn("Help</strong>",id_home)  # preserve author title verbatim
                self.assertIn("topic_ids=20",id_home)
                self.assertNotIn("github.com/masarray/arsonmix/issues",id_home)
                self.assertEqual(feedback_links(id_home), expected)
                self.assertEqual(feedback_links((root/"index.html").read_text("utf-8")), expected)
        with patch("public_community.load_community", return_value=None):
            self.assertNotIn(BASE+"community/",sitemap_xml(BASE))

if __name__ == "__main__":
    unittest.main()
