"""Workflow tests against the built CLI and the opt-in collaboration gateway."""

import base64
import json
import subprocess
import sys
import tempfile
import unittest
import urllib.request
import urllib.error
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.ensemble import BIN, cli, team


class Workspace(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.p = Path(folder.name) / "bird.iflow"
        cli("new", "--out", self.p, "--width", "52", "--height", "28")
        self.version = 0
        self.edit(
            "ada",
            [
                dict(action="add-layer", id="bird"),
                dict(
                    action="draw-fill-circle",
                    path="@bird",
                    sid="eye",
                    cx=10,
                    cy=10,
                    radius=3,
                    rgba=[23, 11, 20],
                ),
                dict(
                    action="draw-fill-circle",
                    path="@bird",
                    sid="wing",
                    cx=40,
                    cy=14,
                    radius=8,
                    rgba=[10, 80, 90],
                ),
            ],
        )

    def edit(self, author, ops):
        self.version = json.loads(
            cli(
                "edit",
                "--project",
                self.p,
                "--author",
                author,
                "--expect",
                str(self.version),
                "--ops-json",
                "-",
                data=ops,
            )
        )["version"]

    def work(self, kind="board", author="ada", **kw):
        reply = team(
            self.p, action="workspace", expect=self.version, author=author, work=dict(kind=kind, **kw)
        )
        self.version = reply["version"]
        return reply

    def patch(self, sid="eye", **values):
        return dict(action="modify-shape", path="@bird", sid=sid, set=values)

    def test_persistence(self):
        self.edit("lee", [self.patch(radius=5, rgba=[90, 60, 80])])
        self.edit("bo", [dict(action="delete-shape", path="@bird", sid="wing")])
        (shape,) = self.work("focus", path="@bird")["nodes"]["@bird"]["shapes"]
        self.assertEqual((shape["sid"], shape["creator"], shape["editor"]), ("eye", "ada", "lee"))
        self.assertEqual(shape["radius"], "5")
        for bad in [
            self.patch(file="oops"),
            self.patch(action="emit"),
            self.patch(radius="bad"),
            dict(
                action="draw-fill-circle", path="@bird", sid="eye", cx=0, cy=0, radius=1, rgba=[0, 0, 0]
            ),
        ]:
            with self.assertRaises(RuntimeError):
                self.edit("other", [bad])
        cli("render", "--in", self.p, "--out", self.p.with_suffix(".svg"), "--svg-strict")
        self.assertIn('r="5"', self.p.with_suffix(".svg").read_text())
        self.assertEqual(self.work()["version"], 3)

    def test_proposals(self):
        self.work("object", id="raptor", name="Hawk", paths=["@bird"])
        post = self.work("propose", "lee", id="color", why="Adjust iris", ops=[self.patch(radius=6)])
        self.assertEqual(set(post["proof"]), {"before", "after", "diff"})
        self.assertEqual(post["feedback"]["changed_pixels"], 0)
        self.work("review", id="color", decision="changes", why="Too large")
        self.work("revise", "lee", id="color", why="Shrink", ops=[self.patch(radius=4)])
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["color"])
        self.work("review", id="color", decision="approved", why="Good")
        self.edit("bo", [self.patch("wing", radius=7)])
        self.assertTrue(self.work("proof", ids=["color"])["ok"])
        published = self.work("publish", ids=["color"])
        self.assertTrue(published["applied"])
        self.assertGreater(published["feedback"]["changed_pixels"], 0)
        view = self.work("focus", object="raptor", region=[3, 4, 15, 12], thumbnail=True)
        self.assertEqual(view["reviews"][0]["reviews"][0]["why"], "Too large")
        self.assertEqual(view["reviews"][1]["state"], "published")
        self.assertEqual(base64.b64decode(view["crop"]["png"])[16:24], bytes.fromhex("0000000f0000000c"))
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["color"])
        cli("history", "--project", self.p, "--undo")
        self.version += 1
        self.assertEqual(self.work()["workspace"]["proposals"]["color"]["state"], "approved")

    def jury_setup(self):
        ids = [f"p{i}" for i in range(5)]
        voters = [f"v{i}" for i in range(5)]
        for i, name in enumerate(ids):
            self.work("propose", "artist" + name, id=name, why="Explore", ops=[self.patch(radius=4 + i)])
        return ids, voters

    def test_jury(self):
        ids, voters = self.jury_setup()
        for roster in (voters[:4], voters[:4] + ["ada"], voters[:4] + ["artistp0"], voters[:4] + ["v0"]):
            with self.assertRaises(RuntimeError):
                self.work("jury", id="shape", voters=roster, ids=ids)
        self.work("jury", id="shape", voters=voters, ids=ids)
        for who, rank in [
            ("ada", ids),
            ("artistp0", ids),
            (voters[0], ids[:-1]),
            (voters[0], ids[:-1] + ["p0"]),
        ]:
            with self.assertRaises(RuntimeError):
                self.work("vote", who, id="shape", rank=rank, why="Readability")
        for i, voter in enumerate(voters):
            self.work("vote", voter, id="shape", rank=ids[i:] + ids[:i], why="Clarity")
            with self.assertRaises(RuntimeError):
                self.work("vote", voter, id="shape", rank=ids, why="Again")
            if i < 4:
                state = self.work()["workspace"]
                self.assertNotIn("ballots", state["juries"]["shape"])
                self.assertTrue(all(p["state"] == "pending" for p in state["proposals"].values()))
                with self.assertRaises(RuntimeError):
                    self.work("review", id="p0", decision="approved", why="Shortcut")
                with self.assertRaises(RuntimeError):
                    self.work("publish", ids=["p0"])
        state = self.work()["workspace"]
        self.assertEqual(state["juries"]["shape"]["winner"], "p0")
        self.assertEqual(state["juries"]["shape"]["scores"]["p0"], dict(rank_sum=15, votes=1))
        self.assertEqual(state["proposals"]["p1"]["state"], "rejected")
        self.assertEqual(state["proposals"]["p0"]["state"], "approved")
        cli("history", "--project", self.p, "--undo")
        self.version += 1
        self.assertEqual(self.work()["workspace"]["juries"]["shape"]["received"], 4)
        self.work("vote", voters[-1], id="shape", rank=ids[1:] + ids[:1], why="Contrast")
        self.assertEqual(self.work()["workspace"]["juries"]["shape"]["winner"], "p1")
        self.assertTrue(self.work("publish", ids=["p1"])["applied"])

    def test_stale_jury(self):
        ids, voters = self.jury_setup()
        self.work("jury", id="first", ids=ids, voters=voters)
        with self.assertRaises(RuntimeError):
            self.work("jury", id="other", ids=ids, voters=voters)
        self.work("revise", "artistp0", id="p0", why="Change", ops=[self.patch(radius=10)])
        self.assertEqual(self.work()["workspace"]["juries"]["first"]["state"], "stale")
        self.work("jury", id="next", ids=ids, voters=voters)
        self.edit("other", [self.patch(cx=12)])
        with self.assertRaises(RuntimeError):
            self.work("vote", voters[0], id="next", rank=ids, why="Contrast")

    def test_alternatives(self):
        proofs = {}
        ids = ["large", "small"]
        for who, key, radius in [("lee", "large", 6), ("sam", "small", 2)]:
            post = self.work("propose", who, id=key, why=key, ops=[self.patch(radius=radius)])
            proofs[key] = post["proof"]["after"]
        version = self.version
        options = self.work("alternatives", ids=ids)["alternatives"]
        self.assertEqual([(o["id"], o["png"]) for o in options], list(proofs.items()))
        self.assertNotEqual(options[0]["png"], options[1]["png"])
        self.assertEqual(self.version, version)
        for who, key, choices in [
            ("ada", "other", ids),
            ("sam", "large", ids),
            ("ada", "large", ids * 2),
        ]:
            with self.assertRaises(RuntimeError):
                self.work("choose", who, id=key, ids=choices, why="Clarity")
        self.assertEqual(self.work()["version"], version)
        self.work("choose", id="small", ids=ids, why="Clarity")
        self.assertEqual(self.version, version + 1)
        board = self.work()["workspace"]["proposals"]
        self.assertEqual(board["large"]["state"], "rejected")
        self.assertEqual(board["small"]["state"], "approved")
        self.assertEqual(board["large"]["reviews"][0]["winner"], "small")
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["large"])
        self.assertTrue(self.work("publish", ids=["small"])["applied"])

    def test_parallel_policies(self):
        from tools.workspace import Client, explore
        from unittest.mock import patch
        from threading import Barrier

        client = Client(self.p, "ada")
        start = client.call("focus", path="@bird")
        choices = [dict(id=i, author=i, direction=i) for i in ("left", "right")]
        barrier = Barrier(2)

        def draw(policy, view):
            choice = view.pop("alternative")
            self.assertEqual(view, start)
            barrier.wait(timeout=5)
            x = 8 if choice["id"] == "left" else 13
            return dict(kind="propose", why=choice["direction"], ops=[self.patch(cx=x)], author="ignored")

        with patch("tools.workspace.run_policy", draw):
            out = explore(client, start, choices, None)
        self.assertEqual([p["id"] for p in out["alternatives"]], ["left", "right"])
        self.assertNotEqual(*[p["png"] for p in out["alternatives"]])
        self.assertEqual(client.call("board")["workspace"]["proposals"]["left"]["author"], "left")
        with self.assertRaises(RuntimeError):
            explore(client, start, choices, None)

    def test_conflict(self):
        for i in ["a", "b"]:
            self.work("propose", "lee", id=i, why=i, ops=[self.patch(radius=6)])
            self.work("review", id=i, decision="approved", why="Good")
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["a", "b"])
        self.edit("bo", [self.patch(radius=2)])
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["a"])
        self.assertEqual(self.work()["workspace"]["proposals"]["a"]["state"], "approved")

    def test_tasks(self):
        self.work("group", id="avian", lead="lee", members=["ada"])
        self.work("task", id="wing", title="Check wing", watch=["@bird"], group="avian")
        self.work("task", id="tips", title="Check tips", needs=["wing"])
        with self.assertRaises(RuntimeError):
            self.work("claim", id="tips")
        self.work("claim", id="wing")
        with self.assertRaises(RuntimeError):
            self.work("claim", "lee", id="wing")
        self.work("escalate", id="wing")
        self.work("submit", "lee", id="wing")
        self.work("complete", id="wing")
        self.work("claim", id="tips")
        self.work("submit", id="tips")
        self.work("complete", "lee", id="tips")
        self.edit("bo", [self.patch(radius=4)])
        tasks = self.work()["workspace"]["tasks"]
        self.assertEqual((tasks["wing"]["state"], tasks["tips"]["state"]), ("open", "blocked"))

    def test_messages(self):
        self.work("subscribe", "lee", paths=["@bird"], threads=["eyes"])
        self.work("comment", thread="eyes", body="Check pupil", path="@bird", sid="eye", point=[12, 11])
        self.work("comment", thread="sky", body="Clear")
        self.work("comment", thread="other", body="Hi", mentions=["lee"])
        self.assertEqual(len(self.work("inbox", "lee", after=2)["messages"]), 2)
        self.assertEqual(set(self.work("focus", path="@bird")["threads"]), {"eyes"})
        self.work("budget", amounts={"tokens": 12})
        self.work("spend", "lee", amounts={"tokens": 8})
        with self.assertRaises(RuntimeError):
            self.work("spend", "lee", amounts={"tokens": 5})
        self.assertEqual(self.work()["workspace"]["used"]["tokens"], 8)

    def test_dependencies_and_delegation(self):
        self.work("task", id="parent", title="Whole drawing")
        self.work("task", id="later", title="Print", needs=["parent"])
        with self.assertRaises(RuntimeError):
            self.work("task", id="cycle", title="Impossible", parent="parent", needs=["later"])
        self.work("task", id="child", title="Inspect", parent="parent")
        self.work("delegate", id="child", to="lee")
        self.assertEqual(self.work()["workspace"]["tasks"]["child"]["owner"], "lee")
        self.work("claim", id="parent")
        self.work("submit", id="parent")
        with self.assertRaises(RuntimeError):
            self.work("complete", id="parent")

    def test_claim_expiry_and_history(self):
        import time

        self.work("task", id="a", title="Check contour")
        self.work("claim", id="a", ttl=1)
        time.sleep(1.05)
        self.work("claim", "lee", id="a")
        self.assertEqual(self.work()["workspace"]["tasks"]["a"]["owner"], "lee")
        with self.assertRaises(RuntimeError):
            cli("history", "--project", self.p, "--undo-author", "ada")
        self.assertEqual(self.work()["version"], 4)
        self.edit("lee", [self.patch(radius=5)])
        cli("history", "--project", self.p, "--checkout", "3")
        self.version += 1
        self.assertEqual(self.work()["workspace"]["tasks"]["a"]["state"], "open")
        self.assertTrue(self.work("inbox", "lee", after=5)["reset"])
        cli("history", "--project", self.p, "--checkout", "5")
        self.version += 1
        self.assertEqual(
            self.work("focus", path="@bird", sid="eye")["nodes"]["@bird"]["shapes"][0]["radius"], "5"
        )

    def test_region_and_triage(self):
        from tools.workspace import Client, triage

        self.edit(
            "lee",
            [dict(action="set-layer", path="@bird", offset=[3, 2]), dict(action="add-layer", id="empty")],
        )
        area = [10, 9, 7, 7]
        view = self.work("focus", region=area, thumbnail=True)
        self.assertEqual([s["sid"] for s in view["nodes"]["@bird"]["shapes"]], ["eye"])
        tile = self.p.with_suffix(".png")
        cli(
            "inspect", "--in", self.p, "--region", ",".join(map(str, area)), "--tile", "--thumbnail", tile
        )
        # Cairo and the CLI use different PNG encoders. Compare decoded pixels.
        crop = self.p.with_name("crop.png")
        crop.write_bytes(base64.b64decode(view["crop"]["png"]))
        for image in (tile, crop):
            cli("new", "--from-image", image, "--out", image.with_suffix(".copy.iflow"))
        diff = cli(
            "inspect",
            "--in",
            tile.with_suffix(".copy.iflow"),
            "--against",
            crop.with_suffix(".copy.iflow"),
        )
        self.assertEqual(json.loads(diff)["changed_pixels"], 0)
        client = Client(self.p, "curator")
        self.assertEqual(len(triage(client)["created"]), 1)
        self.assertEqual(len(triage(client)["created"]), 0)

    def test_no_unreviewed_publication(self):
        self.work("budget", amounts={"renders": 1, "revisions": 0})
        self.work("propose", "lee", id="a", why="Sharpen", ops=[self.patch(radius=4)])
        with self.assertRaises(RuntimeError):
            self.work("review", "lee", id="a", decision="approved", why="Good")
        self.work("review", id="a", decision="approved", why="Good")
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["a"])
        with self.assertRaises(RuntimeError):
            self.work("revise", "lee", id="a", why="Retry", ops=[self.patch(radius=5)])
        self.assertEqual(self.work()["workspace"]["used"], {"renders": 1})

    def test_link_dependencies(self):
        self.edit(
            "ada", [dict(action="add-layer", id="sun"), dict(action="link", path="@bird", source="@sun")]
        )
        self.work("task", id="pose", title="Check position", watch=["@bird"])
        self.work("claim", id="pose")
        self.work("submit", id="pose")
        self.work("complete", id="pose")
        self.work("propose", "lee", id="pose2", why="Sharpen", ops=[self.patch(radius=5)])
        self.work("review", id="pose2", decision="approved", why="OK")
        self.edit("ada", [dict(action="set-layer", path="@sun", offset=[3, 0])])
        self.assertEqual(self.work()["workspace"]["tasks"]["pose"]["state"], "open")
        with self.assertRaises(RuntimeError):
            self.work("publish", ids=["pose2"])

    def test_gateway(self):
        tokens = {
            "a" * 32: dict(author="ada", role="artist"),
            "b" * 32: dict(author="bo", role="critic"),
            "c" * 32: dict(author="curator", role="director"),
            "d" * 32: dict(author="dan", role="observer"),
        }
        cfg = self.p.with_suffix(".json")
        cfg.write_text(json.dumps(tokens))
        with subprocess.Popen(
            [BIN, "serve", "--project", self.p, "--port", "0", "--access", cfg],
            text=True,
            stdout=subprocess.PIPE,
        ) as server:
            try:
                url = server.stdout.readline().strip()

                def post(user, kind, **kw):
                    packet = json.dumps(
                        dict(author="fake", expect=self.version, work=dict(kind=kind, **kw))
                    )
                    req = urllib.request.Request(
                        url + "api",
                        data=packet.encode(),
                        headers={
                            "Content-Type": "application/json",
                            "Authorization": "Bearer " + user * 32,
                        },
                    )
                    with urllib.request.urlopen(req, timeout=4) as r:
                        reply = json.load(r)
                    self.version = reply["version"]
                    return reply

                for user, kind in [
                    ("x", "board"),
                    ("d", "task"),
                    ("a", "choose"),
                    ("a", "publish"),
                    ("b", "propose"),
                ]:
                    with self.assertRaises(urllib.error.HTTPError) as err:
                        post(user, kind)
                    self.assertEqual(err.exception.code, 403)
                    err.exception.close()
                post("a", "propose", id="eye", why="Sharpen", ops=[self.patch(radius=4)])
                post("a", "propose", id="second", why="Bigger", ops=[self.patch(radius=5)])
                ids = ["second", "eye"]
                self.assertEqual(len(post("d", "alternatives", ids=ids)["alternatives"]), 2)
                post("b", "choose", ids=ids, id="eye", why="Good")
                self.assertTrue(post("c", "publish", ids=["eye"])["applied"])
                self.assertEqual(post("d", "board")["workspace"]["proposals"]["eye"]["author"], "ada")
            finally:
                server.terminate()

    def test_mcp(self):
        for radius in [2, 4]:
            self.work("propose", "lee", id=str(radius), why="Size", ops=[self.patch(radius=radius)])
        requests = [
            (
                "initialize",
                dict(
                    protocolVersion="2025-11-25",
                    capabilities={},
                    clientInfo=dict(name="test", version="1"),
                ),
            ),
            ("notifications/initialized", {}),
            (
                "tools/call",
                dict(
                    name="team",
                    arguments=dict(
                        action="workspace",
                        work=dict(kind="focus", path="@bird", thumbnail=True, region=[0, 0, 13, 14]),
                    ),
                ),
            ),
        ]
        requests.append(
            (
                "tools/call",
                dict(
                    name="team",
                    arguments=dict(action="workspace", work=dict(kind="alternatives", ids=["2", "4"])),
                ),
            )
        )
        data = "".join(
            json.dumps(dict(jsonrpc="2.0", method=m, params=p, **({} if i == 1 else {"id": i}))) + "\n"
            for i, (m, p) in enumerate(requests)
        )
        out = subprocess.check_output([BIN, "mcp", "--project", self.p], input=data, text=True)
        choices = json.loads(out.splitlines()[-1])["result"]
        self.assertEqual([a["png"] for a in choices["structuredContent"]["alternatives"]], [0, 1])
        self.assertTrue(all(c["type"] == "image" for c in choices["content"][:2]))
        result = json.loads(out.splitlines()[-2])["result"]
        self.assertEqual(result["structuredContent"]["crop"]["png"], 0)
        self.assertEqual(result["content"][0]["type"], "image")

    def test_discovery_and_joint_publish(self):
        self.edit("bo", [dict(action="add-layer", id="blank")])
        self.assertEqual(self.work("discover")["suggestions"][0]["path"], "@blank")
        for sid in ("wing", "eye"):
            self.work("propose", "lee", id=sid, why="Adjust", ops=[self.patch(sid, radius=5)])
            self.work("review", id=sid, decision="approved", why="OK")
        self.assertTrue(self.work("proof", ids=["eye", "wing"])["ok"])
        self.assertTrue(self.work("publish", ids=["eye", "wing"])["applied"])
        self.assertEqual(
            [s["radius"] for s in self.work("focus", path="@bird")["nodes"]["@bird"]["shapes"]],
            ["5", "5"],
        )


if __name__ == "__main__":
    unittest.main()
