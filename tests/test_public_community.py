"""Community default-off, dual-locale and untrusted configuration contracts."""
from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
import unittest
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from public_community import validate_community, document, community_routes, decorate_home, build_community, ROUTES
from pages_public_origin import sitemap_xml
from public_locale import localize_copy

BASE = "https://masarray.github.io/arsonmix/"
# Reserved .example values are intentionally rejected. This fixture is never
# written to a public site or used for network access.
LIVE = {"origin": "https://unit-test-fixture.discourse.group",
        "categories": {"help": {"slug": "help", "id": 10}, "presets": {"slug": "presets", "id": 11},
                       "tutorials": {"slug": "tutorials", "id": 12}, "feedback": {"slug": "feedback", "id": 13}},
        "topicsEmbed": True, "welcomeTopic": {"slug": "welcome", "id": 20}}

class CommunityTest(unittest.TestCase):
    def test_closed_by_default(self):
        self.assertIsNone(validate_community({"origin": None, "categories": {}, "topicsEmbed": False, "welcomeTopic": None}))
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
        for ids in ({}, dict(LIVE["categories"], help=True), dict(LIVE["categories"], help={"slug": "help", "id": 11}), dict(LIVE["categories"], help={"slug": "../bad", "id": 10})):
            with self.assertRaises(ValueError):
                validate_community(dict(LIVE, categories=ids))

    def test_welcome_topic_rejects_untrusted_routes(self):
        for invalid in (None, {"slug": "../escape", "id": 20}, {"slug": "welcome", "id": 0}):
            with self.assertRaises(ValueError):
                validate_community(dict(LIVE, welcomeTopic=invalid))

    def test_bilingual_page_and_safe_lazy_topic_frame(self):
        for base in (BASE, "https://mix.example.com/"):
            for lang, route in (("en", "community/"), ("id", "id/community/")):
                with self.subTest(base=base, lang=lang):
                    html = document(base, lang, validate_community(LIVE))
                    self.assertIn(f'<html lang="{lang}">', html)
                    self.assertIn(f'href="{base}{route}"', html)
                    self.assertIn(f'href="{base}id/community/"', html)
                    self.assertIn('loading="lazy"', html)
                    self.assertIn('sandbox="allow-top-navigation-by-user-activation"', html)
                    self.assertIn('referrerpolicy="origin"', html)
                    self.assertIn('frame-src https://unit-test-fixture.discourse.group', html)
                    self.assertIn('/new-topic?category_id=10', html)
                    self.assertIn('/c/help/10', html)
                    self.assertIn('/t/welcome/20', html)
                    self.assertIn('type="application/rss+xml"', html)
                    self.assertEqual(html.count("<iframe "), 1)
                    self.assertNotIn("<script", html)
                    self.assertNotIn("api_key", html)
                    self.assertNotIn("noindex", html)

    def test_optional_embed_and_preview(self):
        html = document(BASE, "id", dict(LIVE, topicsEmbed=False))
        self.assertNotIn("<iframe", html)
        self.assertIn("/latest", html)
        preview = document(BASE, "id", None)
        self.assertIn("noindex,nofollow", preview)
        self.assertNotIn("discourse.group", preview)
        self.assertNotIn("<iframe", preview)
        self.assertNotIn("new-topic", preview)

    def test_activation_in_both_sites_and_sitemap(self):
        home = (ROOT / "site/index.html").read_text(encoding="utf-8")
        with patch("public_community.load_community", return_value=LIVE):
            html = decorate_home(home)
            self.assertIn('<a href="./community/">Community</a>', html)
            self.assertIn('Join the community', html)
            localized = localize_copy(html)
            self.assertIn('href="./community/">Komunitas</a>', localized)
            self.assertIn("Gabung komunitas", localized)
            self.assertEqual(community_routes(), ROUTES)
            self.assertIn(BASE + "id/community/", sitemap_xml(BASE))
            self.assertIn(BASE + "community/", sitemap_xml(BASE))
            with TemporaryDirectory() as tmp:
                root = Path(tmp)
                (root / "index.html").write_text(home)
                build_community(root, BASE)
                self.assertTrue((root / "community/index.html").exists())
                self.assertTrue((root / "id/community/index.html").exists())
                self.assertTrue((root / "community.css").exists())
        with patch("public_community.load_community", return_value=None):
            self.assertNotIn(BASE + "community/", sitemap_xml(BASE))

if __name__ == "__main__":
    unittest.main()
