import copy
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import promote_approved_gui as p


class PromotionTests(unittest.TestCase):
    def setUp(self):
        self.pin = p.validate_pin({
            "schema": 1, "base_sha": "a"*40, "source_sha": "b"*40,
            "source_branch": "fix/gui", "ui_run_id": 42,
            "wire_sha256": "c"*64, "css_sha256_16": "d"*16,
        })
        self.run = {"id": 42, "head_sha": "b"*40, "head_branch": "fix/gui",
                    "head_repository": {"full_name": p.REPO},
                    "path": ".github/workflows/ui-smoke.yml",
                    "event": "workflow_dispatch", "status": "completed",
                    "conclusion": "success"}
        self.job = {"name": p.FULL_JOB, "status": "completed", "conclusion": "success"}

    def test_exact_ui(self):
        p.verify_ui(self.pin, self.run, [self.job])
        for field, value in (("head_sha", "e"*40), ("event", "pull_request"),
                             ("conclusion", "failure"), ("status", "in_progress"),
                             ("head_repository", {"full_name": "other/repo"}),
                             ("path", ".github/workflows/p1-windows.yml")):
            with self.subTest(field=field), self.assertRaises(RuntimeError):
                p.verify_ui(self.pin, dict(self.run, **{field: value}), [self.job])
        for jobs in ([], [self.job, self.job], [dict(self.job, conclusion="failure")]):
            with self.assertRaises(RuntimeError):
                p.verify_ui(self.pin, self.run, jobs)

    def test_base_delta_and_integration(self):
        p.verify_base_delta([".github/workflows/pages-publish.yml",
                             "config/approved_gui_promotion.json", "docs/test.md"])
        with self.assertRaises(RuntimeError):
            p.verify_base_delta(["site/preview-v2/index.html"])
        cmp = {"base_commit": {"sha": "b"*40}, "merge_base_commit": {"sha": "b"*40},
               "behind_by": 0}
        self.assertTrue(p.already_integrated(self.pin, "e"*40, cmp))
        self.assertFalse(p.already_integrated(self.pin, "e"*40,
                         dict(cmp, merge_base_commit={"sha": "a"*40}, behind_by=1)))

    def test_manifest(self):
        m = {"sha": "b"*40, "branch": "fix/gui", "canonical_url": "/preview/",
             "kind": "APPROVED_SINGLE_GUI", "live_audio": False,
             "wire_source_sha256": "c"*64,
             "css_compilation": {"runtimeBundleCssSHA256": "d"*16}}
        p.verify_manifest(self.pin, m)
        for key, value in (("sha", "a"*40), ("live_audio", True),
                           ("canonical_url", "/preview-v2/"),
                           ("css_compilation", {"runtimeBundleCssSHA256": "0"*16})):
            with self.assertRaises(RuntimeError):
                p.verify_manifest(self.pin, dict(m, **{key: value}))

    def test_invalid_pin(self):
        for key, value in (("schema", True), ("source_sha", "main"),
                           ("ui_run_id", True), ("source_branch", "../main")):
            with self.assertRaises(RuntimeError):
                p.validate_pin(dict(self.pin, **{key: value}))


if __name__ == "__main__":
    unittest.main()
