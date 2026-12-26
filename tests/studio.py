"""End-to-end tests of the studio, including restart and branch changes."""

import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.ensemble import cli, edit, team


class Studio(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.project = self.folder / "scene.iflow"
        cli("new", "--width", "64", "--height", "48", "--out", self.project)

    def board(self):
        return team(self.project, action="studio")["studio"]

    def event(self, author, kind, **kwargs):
        event = dict(kind=kind, why="Test", **kwargs)
        return team(
            self.project, action="studio", author=author, expect=team(self.project)["version"], event=event
        )["studio"]

    def plan(self):
        self.event("ada", "profile", specialties=["lighting"], style="Gold leaf")
        self.event("lee", "demand", role="lighting", count=2)
        return self.event("ada", "intend", role="lighting", path="@lamp")

    def lamp(self):
        self.plan()
        edit(
            self.project,
            "ada",
            3,
            [dict(action="add-layer", id="lamp", width=10, height=10, fill=[255, 220, 0, 255])],
        )

    def test_supply(self):
        board = self.plan()
        self.assertEqual(
            board["supply"]["lighting"], dict(target=2, planned=1, visible=0, shortage=1, surplus=0)
        )
        self.assertEqual(team(self.project, action="observe", after=3)["studio"], board)
        with self.assertRaisesRegex(RuntimeError, "claimed"):
            edit(self.project, "lee", 3, [dict(action="add-layer", id="lamp")])
        with self.assertRaisesRegex(RuntimeError, "planner"):
            self.event("lee", "cancel", path="@lamp")
        self.assertEqual(self.event("ada", "cancel", path="@lamp")["supply"]["lighting"]["shortage"], 2)
        with self.assertRaisesRegex(RuntimeError, "Stale"):
            team(self.project, action="studio", expect=3, author="ada", event={})
        cli("history", "--project", self.project, "--undo")
        self.assertEqual(self.board(), board)
        cli("history", "--project", self.project, "--checkout", "0")
        self.assertEqual(self.board()["profiles"], {})

    def test_contract(self):
        self.lamp()
        self.event("ada", "offer", path="@lamp", partner="lee", minimum=0.8)
        with self.assertRaisesRegex(RuntimeError, "partner"):
            self.event("ada", "accept", path="@lamp")
        state = self.event("lee", "accept", path="@lamp")
        self.assertTrue(state["contracts"]["@lamp"]["active"])
        self.assertEqual(state["supply"]["lighting"]["visible"], 1)
        hide = [dict(action="set-layer", path="@lamp", visible=False)]
        with self.assertRaisesRegex(RuntimeError, "visibility agreement"):
            edit(self.project, "tom", 6, hide)
        part = dict(author="tom", why="test", ops=hide)
        result = team(self.project, action="merge", expect=6, apply=True, parts=[part])
        self.assertFalse(result["applied"])
        self.event("lee", "release", path="@lamp")
        with self.assertRaisesRegex(RuntimeError, "release agreement"):
            edit(self.project, "ada", 7, [dict(action="delete-node", path="@lamp")])
        self.event("ada", "release", path="@lamp")
        edit(self.project, "tom", 8, hide)
        self.assertEqual(self.board()["supply"]["lighting"]["visible"], 0)

    def test_compare_rendered_pixel_effect(self):
        import base64

        self.lamp()
        self.event("ada", "offer", path="@lamp", partner="lee", minimum=0.7)
        self.event("lee", "accept", path="@lamp")
        before = self.project.read_bytes()
        query = dict(action="counterfactual", expect=6, path="@lamp", watch=["@lamp"], thumbnail=True)
        result = team(self.project, **query)["comparison"]
        self.assertEqual(result["impact"], dict(bounds=[0, 0, 10, 10], changed_pixels=100))
        self.assertEqual(result["with"]["visibility"]["@lamp"], 1)
        self.assertEqual(result["without"]["visibility"]["@lamp"], 0)
        self.assertFalse(result["without"]["contracts"]["@lamp"]["satisfied"])
        self.assertIsNone(result["without"]["edge_center"])
        self.assertGreater(result["with"]["edge_density"], 0)
        for k in ("with", "without"):
            self.assertTrue(base64.b64decode(result[k]["png"]).startswith(b"\x89PNG"))
        self.assertNotEqual(result["with"]["png"], result["without"]["png"])
        query.update(
            path="@awning",
            ops=[dict(action="add-layer", id="awning", width=2, height=10, fill=[0, 0, 0, 255])],
        )
        trial = team(self.project, **query)["comparison"]
        self.assertEqual(trial["with"]["visibility"]["@lamp"], 0.8)
        self.assertEqual(trial["without"]["visibility"]["@lamp"], 1)
        query["ops"][0]["width"] = 4
        with self.assertRaisesRegex(RuntimeError, "visibility agreement"):
            team(self.project, **query)
        query["ops"] = [dict(action="merge-project", file="other.iflow", id="awning")]
        with self.assertRaisesRegex(RuntimeError, "File access"):
            team(self.project, **query)
        self.assertEqual(self.project.read_bytes(), before)
        self.assertEqual(team(self.project)["version"], 6)

    def test_ratings_follow_work(self):
        self.event("ada", "profile", specialties=["sun"], style="warm")
        recipe = dict(
            id="star",
            kind="technique",
            why="glow",
            limits="dark backgrounds",
            parameters={},
            shapes=[["circle", [255, 220, 0], 5, 5, 3]],
        )
        team(self.project, action="remember", author="teacher", expect=1, memory=recipe)
        self.event("ada", "intend", role="sun", path="@sun", technique="star")
        ops = [
            dict(action="add-layer", id="sun"),
            team(self.project, action="recall", id="star", path="@sun")["ops"],
        ]
        parts = [
            dict(author="leo", why="paper", ops=[dict(action="add-layer", id="paper")]),
            dict(author="ada", why="sunrise", ops=ops),
        ]
        self.assertTrue(team(self.project, action="merge", parts=parts, expect=3, apply=True)["applied"])
        with self.assertRaisesRegex(RuntimeError, "self review"):
            self.event("ada", "review", path="@sun", approve=True)
        self.event("critic", "review", path="@sun", approve=True)
        with self.assertRaisesRegex(RuntimeError, "already reviewed"):
            self.event("critic", "review", path="@sun", approve=False)
        self.event("peer", "review", path="@sun", approve=False)
        self.assertEqual(self.board()["reputation"]["ada"]["confidence"], 0.5)
        cli("history", "--project", self.project, "--undo-author", "peer")
        self.assertEqual(self.board()["reputation"]["ada"]["confidence"], 2 / 3)
        self.assertEqual(self.board()["techniques"]["2"]["positive"], 1)
        self.assertNotIn("leo", self.board()["reputation"])


if __name__ == "__main__":
    unittest.main()
