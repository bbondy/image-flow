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

    def test_recorded_streets(self):
        from benchmarks.studio import measure, OUT

        raw = (OUT / "streets.js").read_text()
        result = measure()
        self.assertEqual(json.loads(raw.split(" = ", 1)[1].rstrip(";\n")), result)
        self.assertEqual(result["orders"]["blind"]["services"]["max"], 6)

    def test_retouched_print(self):
        from benchmarks.retouch import OUT, TARGET, revisions
        from benchmarks.commons import change

        rounds = json.loads((OUT / "record.json").read_text())
        rows = [row for rnd in rounds for row in rnd["rows"]]
        replay = json.loads((OUT / "timeline.js").read_text().strip()[5:-1])
        self.assertTrue(replay["done"])
        self.assertEqual([r["id"] for r in rows], list(range(1, len(rows) + 1)))
        self.assertEqual([r.get("number") for r in rows], [f["number"] for f in replay["frames"]])
        frames = [f for f in replay["frames"] if f["number"]]
        self.assertEqual(len(frames), TARGET)
        canvas = {}
        for i, rev in enumerate(revisions(rows)):
            canvas = change(canvas, rev["response"])
            if i:
                self.assertEqual(frames[i - 1]["before"], frames[i - 2]["after"] if i > 1 else replay["base"])
                self.assertNotEqual(frames[i - 1]["before"], frames[i - 1]["after"])
                self.assertEqual(len(canvas), len(frames[i - 1]["after"]))
        self.assertEqual(i, TARGET)

    def test_retouch_group(self):
        from benchmarks.retouch import edit

        old = [1, 6, 10, 10, 4]
        new = [[1, 7, 10, 10, 5], [1, 8, 10, 10, 3]]
        canvas = {"lamp": dict(id="lamp", z=1, shapes=[old])}
        proposal = {"patch": [dict(id="lamp", replace={"1": new})]}
        self.assertEqual(edit(canvas, proposal)["lamp"]["shapes"], new)
        self.assertEqual(canvas["lamp"]["shapes"], [old])

    def test_directed_print(self):
        from benchmarks.specialists import OUT, summary, verify

        record = json.loads((OUT / "record.json").read_text())
        replay = json.loads((OUT / "timeline.js").read_text().strip()[5:-1])
        steps = verify(record)
        self.assertTrue(replay["done"])
        self.assertEqual(replay["plans"], [p["plan"] for p in record["plans"]])
        self.assertEqual(replay["skills"], record["skills"])
        history = replay["frames"]
        self.assertEqual([f["id"] for f in history], [e["id"] for e in record["events"]])
        stats = summary(record)
        self.assertEqual(history[-1]["tokens"], stats["output_tokens"])
        self.assertEqual(history[-1]["shapes"], stats["shapes"])
        self.assertEqual(len(history[-1]["image"]), len(steps[-1]["canvas"]))
        for f in history:
            self.assertTrue(all(0 <= k < len(replay["bank"]) for k in f["image"]))

    def test_directed_waves(self):
        from benchmarks.specialists import ROSTER, SKILLS, check, verify

        self.assertEqual(len(set(SKILLS)), 59)
        ids = list(reversed(ROSTER))
        plans, events = [], []
        n = 0
        for wave in range(1, 5):
            batches = []
            for _ in range(5):
                n += 1
                group, ids = ids[:3], ids[3:]
                batches.append([[i, "test", 300] for i in group])
                for i in reversed(group):  # finish order differs from director's order
                    events.append(dict(batch=n, turn=wave, id=i, response={}, error="",
                                       seconds=n, usage={"output_tokens": 1}))
            plans.append({"plan": {"batches": batches}})
        events.append(dict(events[-1], batch=n + 1, turn=5, id=0))
        record = dict(plans=plans, skills=SKILLS, events=events)
        self.assertEqual(len(verify(record)), 21)
        events[0], events[3] = events[3], events[0]
        with self.assertRaises(ValueError):
            verify(record)
        with self.assertRaises(ValueError):
            check({"batches": [[[1, "draw", 100], [1, "review", 100]]]}, {1, 2})
        with self.assertRaises(ValueError):
            check({"batches": [[[1, "draw", 100]]]}, {1, 2})

    def test_specialist_patch(self):
        from benchmarks.specialists import expand
        from benchmarks.commons import accept

        old = [[1, 0, 9, 9, 4], [1, 1, 9, 9, 3], [1, 6, 9, 9, 2]]
        new = [1, 8, 9, 9, 2]
        base = {"lamp": dict(id="lamp", z=10, shapes=old)}
        live = base.copy()
        patch = dict(id="lamp", remove=[2], replace={"3": new})
        reply = expand(base, dict(patch=[patch]))
        self.assertEqual(accept(live, base, reply), ["lamp"])
        self.assertEqual(live["lamp"]["shapes"], [old[0], new])
        self.assertEqual(base["lamp"]["shapes"], old)
        with self.assertRaisesRegex(ValueError, "Stale layer"):
            accept(live, base, reply)
        for indexes in ([0], [3], [4]):
            with self.assertRaises(ValueError):
                expand(base, dict(patch=[dict(patch, remove=indexes)]))

    def test_peer_archive(self):
        from benchmarks.commons import OUT, ordered, replay, totals

        record = json.loads((OUT / "record.json").read_text())
        published = json.loads((OUT / "timeline.js").read_text().strip()[5:-1])
        for group, turns in (("team", 90), ("solo", 3)):
            events = record[group]
            self.assertEqual(len(events), turns)
            self.assertLessEqual(totals(events)["admitted"], record["budget"])
            steps = list(replay(events))
            self.assertEqual(len(steps), len(published[group]))
            for state, stored in zip(steps, published[group]):
                self.assertEqual(state["reports"], stored["reports"])
                self.assertEqual(len(stored["image"]), len(state["canvas"]))
                self.assertEqual(
                    stored["owners"], [state["authors"][layer["id"]] for layer in ordered(state["canvas"])]
                )
        self.assertEqual(
            {item["peer"] for item in published["impact"] if item["pixels"]}, set(range(1, 31))
        )
        self.assertEqual(totals(record["team"])["messages"], 49)

    def test_peer_canvas(self):
        from benchmarks.commons import accept, ordered, references, schedule

        def put(name, z):
            return dict(put=[dict(id=name, z=z, shapes=[[1, 7, 2, 3, 4]])])

        canvas = {}
        accept(canvas, {}, put("b", 4))
        accept(canvas, {}, put("a", 4))
        self.assertEqual([l["id"] for l in ordered(canvas)], ["a", "b"])
        snapshot = canvas.copy()
        accept(canvas, snapshot, dict(add=[dict(id="b", shapes=[[1, 8, 3, 4, 1]])]))
        self.assertEqual(len(snapshot["b"]["shapes"]), 1)
        with self.assertRaisesRegex(ValueError, "Stale"):
            accept(canvas, snapshot, dict(drop=["b", "a"]))
        self.assertEqual(len(canvas), 2)
        accept(canvas, snapshot, dict(drop=["a"]))
        self.assertEqual(list(canvas), ["b"])
        self.assertEqual(references(dict(say="#4, @5 and peer 26. x=410", to=[5, 11])), [4, 5, 11, 26])
        for r in (1, 2, 3):
            self.assertEqual(
                sorted(i for k, ids in schedule(True) if k == r for i in ids), list(range(1, 31))
            )

    def test_evolution_archive(self):
        from benchmarks.evolution import OUT, playback, LIMIT, apply, variants
        from benchmarks.atelier import count, focus

        record = json.loads((OUT / "record.json").read_text())
        view = json.loads((OUT / "study.js").read_text().split("=", 1)[1].rstrip(";\n"))
        base, finalists, tried, winners, result = playback(record)
        self.assertEqual(view["shortlist"], finalists)
        self.assertEqual(view["chosen"], tried)
        self.assertEqual(view["selected"], winners)
        self.assertIn(winners, variants(tried))
        self.assertEqual(winners, [9, 17])
        self.assertEqual(view["after"], count(result))
        self.assertEqual(len(view["entries"]), 30)
        for row, p in zip(view["entries"], record["proposals"]):
            candidate = apply(base, [p], limit=LIMIT)
            self.assertEqual(row["box"], focus(base, candidate))
            self.assertEqual(row["delta"], count(candidate) - count(base))
            self.assertEqual(len(row["frame"]), len(base))

    def test_evolution_ballot(self):
        from benchmarks.evolution import advance, variants, validate

        self.assertEqual(variants([]), [[]])
        self.assertEqual(variants([4]), [[], [4]])
        self.assertEqual(variants([3, 7]), [[], [3, 7], [3], [7]])
        self.assertIn([7, 9], variants([3, 7, 9]))
        for invalid in ([1, 1], [8], [True], [1, 2, 3]):
            with self.assertRaises(ValueError):
                validate([1, 2, 3], invalid, 2)
        with self.assertRaises(ValueError):
            advance([1, 2], dict(keep=[1], notes={"1": "Good"}))

    def test_review_archive(self):
        from benchmarks.atelier import OUT, playback, summarize, count, SPECIALISTS

        archive = json.loads((OUT / "drawings.json").read_text())
        study = json.loads((OUT / "study.js").read_text().split("=", 1)[1].rstrip(";\n"))
        for group, turns in (("solo", 4), ("crew", 45)):
            data = archive[group]
            stages, rounds, pick = playback(data, group)
            published = study[group]
            self.assertEqual(published["picked"], pick)
            self.assertEqual(published["stats"], dict(summarize(data), shapes=[count(l) for l in stages]))
            self.assertEqual(published["stats"]["turns"], turns)
            for stage, frame in zip(stages, published["stages"]):
                self.assertEqual(len(stage), len(frame))
                self.assertTrue(all(0 <= idx < len(study["bank"]) for idx in frame))
            for r, review in zip(rounds, published["reviews"]):
                self.assertEqual(r["decision"], review["decision"])
                self.assertEqual(set(review["options"]), set(SPECIALISTS) if group == "crew" else set())

    def test_review_choices(self):
        from benchmarks.atelier import choose, focus

        base = [dict(shapes=[[0, 0, 0, 0, 1200, 800]])]
        edits = dict(light=dict(why="Star", edits=[dict(layer=1, add=[[1, 8, 1, 1, 1]])]))
        for invalid in [["missing"], ["light", "light"]]:
            with self.assertRaises(ValueError):
                choose(base, edits, dict(accept=invalid))
        self.assertEqual(choose(base, edits, dict(accept=[])), base)
        self.assertIsNone(focus(base, base))
        changed = choose(base, edits, dict(accept=["light"]))
        self.assertEqual(focus(base, changed), [0, 0, 150, 100])

    def test_review_patches(self):
        from benchmarks.patches import apply

        base = [dict(shapes=[[0, 1, 2, 3, 5, 6], [3, 2, 1, 1, 2, 2, 3, 1], [1, 3, 2, 3, 1]])]
        move = dict(why="Join", edits=[dict(layer=1, shift=[-2, 5], remove=[3])])
        light = dict(why="Glint", edits=[dict(layer=1, add=[[4, 8, 2, 4, 6, 8]])])
        combined = apply(base, [light, move])
        self.assertEqual(combined, apply(base, [move, light]))
        self.assertEqual(
            combined[0]["shapes"], [[0, 1, 0, 8, 5, 6], [3, 2, -1, 6, 0, 7, 1, 6], [4, 8, 2, 4, 6, 8]]
        )
        self.assertEqual(len(base[0]["shapes"]), 3)
        with self.assertRaises(ValueError):
            apply(base, [move, move])
        with self.assertRaises(ValueError):
            apply(base, [light], limit=3)
        for bad in [
            dict(layer=0),
            dict(layer=1, remove=[4]),
            dict(layer=1, add=[[1, 66, 1, 2, 3]]),
            dict(layer=1, action="delete"),
        ]:
            with self.assertRaises(ValueError):
                apply(base, [dict(why="Invalid", edits=[bad])])

    def test_sky_ferry(self):
        from benchmarks.direction import OUT, project
        from xml.etree import ElementTree

        run = json.loads((OUT / "drawings.json").read_text())
        credits = json.loads((OUT / "credits.js").read_text().split("=", 1)[1].rstrip(";\n"))
        for name, sessions in (("crew", 31), ("solo", 1)):
            actual = project(self.folder, run, name == "crew")
            self.assertEqual(actual["stats"]["sessions"], sessions)
            stored = credits[name]
            svg = ElementTree.fromstring(stored.pop("svg"))
            self.assertEqual(stored, actual)
            self.assertEqual(len(svg), actual["stats"]["layers"])
            generated = ElementTree.parse(self.folder / (name + ".svg")).getroot()
            self.assertEqual(ElementTree.tostring(generated), ElementTree.tostring(svg))

    def test_connecting_geometry(self):
        from tools.director import draw_connected

        seen = {}

        def draw(key, refs):
            seen[key] = refs
            return key.upper()

        order = ["tail", "sky", "body", "lantern"]
        links = {"tail": ["body"], "lantern": ["tail", "body"]}
        draw_connected(order, links, draw, concurrency=2)
        self.assertEqual(
            seen,
            {"body": {}, "sky": {}, "tail": {"body": "BODY"}, "lantern": {"tail": "TAIL", "body": "BODY"}},
        )
        for bad in ({"tail": ["fin"]}, {"tail": ["body"], "body": ["tail"]}):
            seen.clear()
            with self.assertRaises(ValueError):
                draw_connected(order, bad, draw)
            self.assertEqual(seen, {})

    def test_director_and_independent_artists(self):
        from tools.director import direct

        def policy(message):
            self.assertIn("Autumn", message)
            return dict(
                vision="A floating port",
                ideas=[
                    dict(role="dock", pitch="Anchor the scene", box=[0, 20, 64, 28]),
                    dict(role="light", pitch="Mark a homecoming", box=[2, 3, 8, 8]),
                ],
            )

        direct(self.project, "guide", "Autumn", 2, policy)
        self.assertEqual(team(self.project)["version"], 0)
        board = direct(self.project, "guide", "Autumn", 2, policy, publish=True)
        self.assertEqual(set(board["ideas"]), {"r1-1", "r1-2"})
        self.event("ada", "profile", style="foil", specialties=["boat"])
        self.event("lee", "decline", idea="r1-2")
        self.event("ada", "intend", path="@pier", role="lighthouse", ideas=["r1-1", "r1-2"])
        with self.assertRaisesRegex(RuntimeError, "unavailable"):
            self.event("ada", "intend", path="@other", role="dock", ideas=["r1-1"])
        self.event("ada", "cancel", path="@pier")
        self.assertEqual(self.board()["ideas"]["r1-2"]["declines"], {"lee": "Test"})
        self.event("guide", "retire-idea", idea="r1-2")
        opportunities = team(self.project, action="observe")["opportunities"]
        self.assertEqual([o["id"] for o in opportunities if o["kind"] == "idea"], ["r1-1"])
        self.event("ada", "intend", path="@pier", role="flying dock", ideas=["r1-1"])
        edit(self.project, "ada", 7, [dict(action="add-layer", id="pier", fill=[22, 23, 24, 255])])
        self.assertEqual(self.board()["ideas"]["r1-1"]["state"], "delivered")
        self.assertEqual(self.board()["deliveries"]["@pier"]["ideas"], ["r1-1"])
        edit(self.project, "ada", 8, [dict(action="delete-node", path="@pier")])
        self.assertEqual(self.board()["ideas"]["r1-1"]["state"], "open")
        cli("history", "--project", self.project, "--undo")
        self.assertEqual(self.board()["ideas"]["r1-1"]["state"], "delivered")

    def test_direction_is_data_only(self):
        for bad in (dict(ops=[]), dict(box=[-4, 0, 1, 1]), dict(box=[0, 0, 64, 50])):
            with self.assertRaisesRegex(RuntimeError, "Studio"):
                self.event(
                    "guide",
                    "direction",
                    vision="sunset",
                    ideas=[dict(role="light", pitch="Glimmer", **bad)],
                )
        self.event("guide", "direction", vision="sunset", ideas=[dict(role="light", pitch="Glimmer")])
        self.event("guide", "profile", style="gold", specialties=["light"])
        with self.assertRaisesRegex(RuntimeError, "own pitch"):
            self.event("guide", "intend", role="light", path="@sun", ideas=["r1-1"])
        with self.assertRaisesRegex(RuntimeError, "proposer"):
            self.event("else", "retire-idea", idea="r1-1")
        self.assertEqual(self.board()["ideas"]["r1-1"]["state"], "open")

    def test_supply(self):
        board = self.plan()
        self.assertEqual(
            board["supply"]["lighting"], dict(target=2, planned=1, visible=0, shortage=1, surplus=0)
        )
        view = team(self.project, action="observe", after=3)
        self.assertEqual(view["studio"], board)
        self.assertIn(
            dict(kind="shortage", role="lighting", count=1, why="Test", unfilled=False),
            view["opportunities"],
        )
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

    def test_plan_and_audition(self):
        from tools.habitat import tick
        from tools.studio import audition, propose

        self.lamp()
        self.event("tom", "profile", style="Silhouettes", specialties=["lighting"])
        self.event("lee", "demand", role="grove", count=2)
        bid = propose(
            self.project,
            "tom",
            "@tree",
            ["lighting", "grove"],
            "Need shade",
            neighbors=["@lamp"],
            expect=6,
            publish=True,
        )
        self.assertEqual(bid["intent"]["role"], "grove")
        self.assertEqual(bid["ranked"][1]["repeats"], 1)

        def tree(x):
            return [
                dict(action="add-layer", id="tree", width=4, height=4, fill=[0, 130, 0, 255]),
                dict(action="set-layer", path="@tree", offset=[x, 0]),
            ]

        brief = dict(path="@tree", watch=["@lamp"])
        options = [tree(0), tree(20)]
        scores = audition(self.project, "tom", options, brief, expect=7)
        self.assertFalse(scores[0]["accepted"])
        self.assertTrue(scores[1]["accepted"])
        self.assertEqual(scores[1]["votes"]["distinctness"]["shortage_reduction"], 1)

        def spoil(pair, brief):
            pair["impact"].clear()
            return dict(accept=True, score=1)

        def verify(pair, brief):
            self.assertEqual(pair["impact"]["changed_pixels"], 16)
            return dict(accept=False, score=0)

        result = audition(self.project, "tom", options, brief, expect=7, critics=dict(a=spoil, b=verify))
        self.assertFalse(any(r["accepted"] for r in result))

        def try_options(items):
            return tick(
                self.project,
                "tom",
                lambda view: dict(choices=items, brief=brief),
                self.folder / "tick.json",
                {},
            )

        self.assertIsNone(try_options(options[:1])["winner"])
        self.assertEqual(team(self.project)["version"], 7)
        self.assertEqual(try_options(options)["winner"], 1)
        self.assertEqual(self.board()["deliveries"]["@tree"]["visible"], 1)

    def test_ratings_follow_work(self):
        self.event("ada", "profile", specialties=["sun"], style="warm")
        recipe = dict(
            id="star",
            role="sun",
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
        from tools.studio import mentors

        self.event("leo", "profile", specialties=["sun"], style="gouache")
        self.assertEqual(mentors(self.board(), "sun", {})["artists"][0]["author"], "ada")
        self.assertEqual(
            mentors(self.board(), "sun", team(self.project)["knowledge"])["techniques"][0]["confidence"],
            2 / 3,
        )
        team(
            self.project,
            action="remember",
            author="teacher",
            expect=team(self.project)["version"],
            memory=recipe,
        )
        self.assertEqual(
            mentors(self.board(), "sun", team(self.project)["knowledge"])["techniques"][0]["confidence"],
            0.5,
        )


if __name__ == "__main__":
    unittest.main()
