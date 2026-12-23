"""Public topic admission, bounded refresh and exact escaped row contracts."""
import json
from pathlib import Path
import sys
import unittest
from unittest.mock import patch
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/"scripts"))
from public_community_topics import MAX_RESPONSE, parse_latest, validate_snapshot, load_public_topics, render_topic_rows
from public_community import load_community, render_live_list

CFG={"origin":"https://fixture-forum.discourse.group","categories":{"help":{"id":4},"presets":{"id":5},"tutorials":{"id":6},"feedback":{"id":7}},
     "welcomeTopic":{"id":20,"slug":"welcome"},"topicsEmbed":True}
DATE="2026-12-23"
def payload(rows):
    return json.dumps({"topic_list":{"topics":rows}}).encode()

class PublicTopicsTest(unittest.TestCase):
    def test_only_admitted_public_topics_and_plain_text(self):
        rows=[
            {"id":20,"category_id":3,"title":"Welcome :wave:","created_at":"2026-12-22T21:08:03Z"},
            {"id":21,"category_id":4,"title":"No audio <script>alert(1)</script>","last_posted_at":"2026-12-23T01:00:00Z",
             "excerpt":"<img src=x onerror=bad()>","users":[{"email":"private@example.invalid"}]},
            {"id":21,"category_id":4,"title":"duplicate"},
            {"id":22,"category_id":7,"title":"Tentang kategori Saran"},
            {"id":23,"category_id":2,"title":"Private staff"},
            {"id":24,"category_id":99,"title":"Other category"},
            {"id":True,"category_id":4,"title":"invalid ID"},
            {"id":25,"category_id":5,"title":"My preset"}]
        snapshot=parse_latest(payload(rows),CFG,DATE)
        self.assertEqual([item["id"] for item in snapshot["topics"]],[20,21,25])
        self.assertEqual(snapshot["topics"][0]["title"],"Welcome")
        self.assertEqual(snapshot["topics"][0]["category"],"welcome")
        self.assertEqual(snapshot["topics"][1]["date"],DATE)
        html=render_topic_rows(snapshot,CFG,id_lang=True)
        self.assertIn("Welcome",html)
        self.assertIn("&lt;script&gt;",html)
        self.assertNotIn("<script>",html)
        self.assertNotIn("private@example",html)
        self.assertNotIn("onerror",html)
        self.assertIn(CFG["origin"]+"/t/21",html)
        self.assertIn(CFG["origin"]+"/t/welcome/20",html)
        embed=render_live_list(CFG,snapshot,True)
        self.assertIn("topic_ids=20,21,25",embed)
        self.assertNotIn("<iframe",embed)

    def test_rejects_oversize_and_schema_invalid_data(self):
        for raw in (b"",b"x"*(MAX_RESPONSE+1),b'{"topic_list":[]}',b'{"topic_list":{"topics":null}}'):
            with self.subTest(raw=raw[:30]),self.assertRaises(ValueError):
                parse_latest(raw,CFG,DATE)

    def test_snapshot_rejects_origin_and_bad_categories(self):
        good=parse_latest(payload([{"id":20,"title":"Welcome","category_id":3}]),CFG,DATE)
        for wrong in (dict(good,origin="https://evil.example"),dict(good,checkedDate="bad"),
                      dict(good,topics=[dict(good["topics"][0],category="private")]),
                      dict(good,topics=[dict(good["topics"][0],category=[])]),
                      dict(good,topics=[dict(good["topics"][0],id=True)])):
            with self.assertRaises(ValueError):
                validate_snapshot(wrong,CFG)

    def test_valid_empty_is_authoritative_not_fake(self):
        empty=parse_latest(payload([]),CFG,DATE)
        self.assertEqual(empty["topics"],[])
        self.assertNotIn("topic_ids=",render_live_list(CFG,empty,True))
        self.assertIn("Belum ada diskusi",render_topic_rows(empty,CFG,id_lang=True))
        with patch("public_community_topics.fetch_latest",return_value=empty):
            self.assertEqual(load_public_topics(CFG,refresh=True),empty)

    def test_network_failure_retains_verified_seed(self):
        cfg=load_community()
        if cfg is None:
            self.skipTest("Community not configured")
        seed=load_public_topics(cfg)
        with patch("public_community_topics.fetch_latest",side_effect=TimeoutError("network")):
            self.assertEqual(load_public_topics(cfg,refresh=True),seed)

    def test_verified_current_seed_is_not_fictitious(self):
        cfg=load_community()
        if cfg is None:
            self.skipTest("Community not configured")
        seed=load_public_topics(cfg)
        validate_snapshot(seed,cfg)
        self.assertTrue(all(item["category"] in set(cfg["categories"])|{"welcome"} for item in seed["topics"]))
        self.assertTrue(any(item["id"]==cfg["welcomeTopic"]["id"] for item in seed["topics"]))
        self.assertIn(cfg["origin"]+"/t/"+cfg["welcomeTopic"]["slug"],render_topic_rows(seed,cfg,id_lang=True))

if __name__=="__main__":
    unittest.main()
