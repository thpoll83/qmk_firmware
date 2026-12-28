# SPDX-License-Identifier: GPL-2.0-only
"""Tests for dev/tools/perf_references.py. No network."""
import io
import json
import os
import sys
import unittest
import zipfile

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import perf_references as pr  # noqa: E402


def release(tag, *assets, **extra):
    return {"tag_name": tag, "assets": [{"name": n, "id": i} for i, n in enumerate(assets)], **extra}


def artifact(num, sha, branch="PolyKybd", fork=False, **extra):
    return {"id": num, "created_at": f"2026-12-{num:02d}", "expired": False,
            "workflow_run": {"head_sha": sha, "head_branch": branch, "repository_id": 1,
                             "head_repository_id": 2 if fork else 1}, **extra}


def archive(files):
    buf = io.BytesIO()
    with zipfile.ZipFile(buf, "w") as z:
        for name, text in files.items():
            z.writestr(name, text)
    return buf.getvalue()


class ReleaseTest(unittest.TestCase):
    def test_newest_release_with_a_report(self):
        rels = [release("PolyKybd-fw-v3", "a.bin"), release("PolyKybd-fw-v2", "a.bin", "perf_split72_v2.0.json"),
                release("PolyKybd-fw-v1", "perf_split72_v1.0.json")]
        self.assertEqual(pr.pick_release(rels, ""), ("2.0", 1))

    def test_not_the_release_being_measured_or_a_draft(self):
        rels = [release("t3", "perf_split72_v3.json", draft=True), release("t2", "perf_split72_v2.json"),
                release("t1", "perf_split72_v1.json")]
        self.assertEqual(pr.pick_release(rels, "t2"), ("1", 0))

    def test_none(self):
        self.assertIsNone(pr.pick_release([release("t", "x.bin")], ""))


class BeforeTest(unittest.TestCase):
    def test_only_our_branch_and_tags_newest_first(self):
        arts = [artifact(1, "a"), artifact(5, "b", branch="feature/x"), artifact(6, "c", fork=True),
                artifact(3, "d", branch="PolyKybd-fw-v1.2.3"), artifact(7, "e", expired=True), artifact(8, "me")]
        self.assertEqual([a["id"] for a in pr.reference_runs(arts, "me")], [3, 1])

    def api(self, statuses, zips):
        arts = {"artifacts": [artifact(3, "new"), artifact(2, "old")]}

        def call(path, accept=None):
            if "/compare/" in path:
                pair = path.split("/compare/")[1].split("?")[0]
                return json.dumps(statuses[pair]).encode()
            if path.endswith("/zip"):
                return zips[int(path.split("/")[-2])]
            return json.dumps(arts).encode()
        return call

    def test_skips_a_commit_outside_the_history_and_a_failed_run(self):
        good = archive({"perf-report.json": '{"schema": 1}'})
        diverged = {"new...head": {"status": "diverged"}, "old...head": {"status": "ahead"},
                    "old...base": {"ahead_by": 4}}
        self.assertEqual(pr.find_before("r", "head", "base", self.api(diverged, {2: good})),
                         ("old, 4 commits before the base", {"schema": 1}))
        ahead = {"new...head": {"status": "ahead"}, "old...head": {"status": "ahead"}}
        failed = archive({"perf-run.log": "x"})
        self.assertEqual(pr.find_before("r", "head", "old", self.api(ahead, {3: failed, 2: good}))[0], "old")


if __name__ == "__main__":
    unittest.main()
