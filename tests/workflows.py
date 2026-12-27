"""Cross-process regression tests for the public CLI, MCP and viewer."""
import base64
import concurrent.futures
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import urllib.error
import urllib.request
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from ensemble import BIN, combine, dispatch


def run(*args, data=None, fail=False):
    process = subprocess.run([BIN, *args], input=data, text=True, capture_output=True, timeout=30)
    if bool(process.returncode) != fail:
        raise AssertionError(f"{args}: {process.stdout} {process.stderr}")
    return process.stderr if fail else process.stdout


class Workflows(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)
        self.doc = self.folder / "project.iflow"
        run("new", "--width", "48", "--height", "32", "--out", self.doc)

    def edit(self, *args, **kwargs):
        return run("edit", "--project", self.doc, *args, **kwargs)

    def history(self, *args):
        return json.loads(run("history", "--project", self.doc, *args))

    def inspect(self, *args):
        return json.loads(run("inspect", "--in", self.doc, *args))

    def test_parallel_updates_and_conflicts(self):
        def add(n):
            return json.loads(self.edit("--op", f"add-layer id=item{n}", "--author", f"agent{n}"))
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            versions = [s["version"] for s in pool.map(add, range(30))]
        self.assertEqual(sorted(versions), list(range(1, 31)))
        nodes = json.loads(run("info", "--in", self.doc, "--json"))["root"]["children"]
        self.assertEqual({n["id"] for n in nodes}, {f"item{i}" for i in range(30)})
        before = self.doc.read_bytes()
        self.assertIn("Stale", self.edit("--expect", "29", "--op", "add-layer", fail=True))
        self.edit("--op", "add-layer", "--op", "delete-node path=@missing", fail=True)
        self.edit("--op", "add-layer id=item0", fail=True)
        self.assertEqual(before, self.doc.read_bytes())
        self.assertEqual(self.history()["head"], 30)

    def test_creators_and_operation_targets(self):
        self.edit("--author", "ada", "--op", "add-group id=sky", "--op", "add-layer parent=/0 id=star")
        self.edit("--author", "lee", "--op", "set-layer path=/0/0 offset=1,1",
                  "--op", "duplicate-node path=/0/0 id=moon")
        tree = json.loads(run("info", "--in", self.doc, "--json"))["root"]["children"]
        self.assertEqual([tree[0]["creator"], tree[0]["children"][0]["creator"], tree[1]["creator"]],
                         ["ada", "ada", "lee"])
        rev = self.history()["revisions"][2]
        self.assertEqual((rev["author"], rev["ops"][0]["path"]), ("lee", "@star"))

    def test_spatial(self):
        self.edit("--author", "ada", "--op", "add-group id=g", "--op", "set-group path=@g offset=2,0",
                  "--op", "add-layer id=a parent=@g width=2 height=4 fill=255,0,0,255",
                  "--op", "add-layer id=b width=3 height=2 fill=0,255,0,255",
                  "--op", "mask-enable path=@b", "--op", "mask-set-pixel path=@b x=2 y=1 rgba=0,0,0,0")
        data = self.inspect("--spatial", "--point", "2,0", "--region", "0,0,10,4")
        self.assertEqual([hit["selector"] for hit in data["hits"]], ["@b", "@a"])
        self.assertEqual(data["overlaps"], [{"layers": ["@a", "@b"], "pixels": 1}])
        self.assertEqual(data["largest_empty"], [4, 0, 6, 4])
        self.assertEqual(self.inspect("--hide", "@g", "--spatial")["overlaps"], [])
        self.assertIsNone(self.inspect("--spatial", "--region", "2,0,2,4")["largest_empty"])

    def test_feedback(self):
        result = json.loads(self.edit("--op", "add-layer id=a", "--op", "set-pixel path=@a x=3 y=9 rgba=1,2,3,255"))
        feedback = result["feedback"]
        self.assertEqual(feedback["bounds"], [3, 9, 1, 1])
        self.assertEqual(feedback["changed_pixels"], 1)
        for kind in ("before", "after", "diff"):
            self.assertTrue(Path(feedback[kind]).read_bytes().startswith(b"\x89PNG"))
        self.assertEqual(json.loads(self.edit("--op", "delete-node path=@a"))["feedback"]["changed_pixels"], 1)

    def test_claims(self):
        def reserve(author, *args, **kwargs):
            return run("reserve", "--project", self.doc, "--author", author, *args, **kwargs)
        self.edit("--op", "add-layer id=ink")
        claim = json.loads(reserve("ada", "--region", "0,0,12,32"))[0]
        self.assertEqual(self.inspect("--spatial")["largest_empty"], [12, 0, 36, 32])
        reserve("lee", "--region", "11,1,2,2", fail=True)
        reserve("lee", "--release", str(claim["id"]), fail=True)
        self.edit("--author", "ada", "--op", "add-layer id=cover fill=255,255,255,255")
        self.edit("--author", "lee", "--op", "set-pixel path=@ink x=2 y=2 rgba=1,1,1,255", fail=True)
        run("history", "--project", self.doc, "--author", "lee", "--undo", fail=True)
        self.edit("--author", "lee", "--op", "set-pixel path=@ink x=12 y=2 rgba=1,1,1,255")
        self.assertEqual(json.loads(reserve("ada", "--release", str(claim["id"]))), [])
        self.edit("--author", "lee", "--op", "set-pixel path=@ink x=2 y=2 rgba=1,1,1,255")

    def test_selective_undo(self):
        self.edit("--author", "base", "--op", "add-layer id=ink")
        self.edit("--author", "ada", "--op", "add-layer", "--op", "set-pixel path=@ink x=1 y=1 rgba=1,1,1,255")
        self.edit("--author", "lee", "--op", "add-layer", "--op", "set-layer path=/2 name=kept",
                  "--op", "set-pixel path=@ink x=2 y=2 rgba=2,2,2,255")
        self.history("--undo-author", "ada")
        self.assertEqual(self.inspect()["occupied"], 1)
        self.assertEqual(self.inspect("--point", "2,2")["rgba"], [2,2,2,255])
        self.assertIn("@2", run("info", "--in", self.doc))
        self.history("--undo")
        self.assertEqual(self.inspect()["occupied"], 2)
        self.history("--redo")
        self.edit("--author", "ada", "--op", "add-layer id=again")
        self.history("--undo-author", "lee")
        self.assertEqual(self.inspect()["occupied"], 0)
        self.assertIn("@again", run("info", "--in", self.doc))
        self.edit("--author", "lee", "--op", "set-layer path=@again opacity=0.2")
        before = self.doc.read_bytes()
        self.assertIn("conflict", run("history", "--project", self.doc, "--undo-author", "ada", fail=True))
        self.assertEqual(self.doc.read_bytes(), before)

    def test_incremental_storage(self):
        history = Path(str(self.doc) + ".history")
        states = [self.doc.read_bytes()]
        for i in range(12):
            self.edit("--op", "add-layer fill=10,20,30,255" if i % 3 != 2 else "delete-node path=/0")
            states.append(self.doc.read_bytes())
        self.assertEqual(sorted(p.name for p in history.glob("*.iflow")), ["0.iflow", "10.iflow"])
        self.assertLess((history / "1.delta").stat().st_size, len(states[1]))
        for i in (2, 3, 9, 10, 12):
            self.history("--checkout", str(i))
            self.assertEqual(self.doc.read_bytes(), states[i])
        self.assertFalse((history / "restore.tmp").exists())
        (history / "11.delta").write_bytes(b"truncated")
        run("history", "--project", self.doc, "--undo", fail=True)
        self.assertEqual(self.doc.read_bytes(), states[-1])

    def test_retained_svg(self):
        source = self.folder / "star.svg"
        original = ('<svg viewBox="0 0 500 500"><!-- keep -->'
                    '<g id="sky"><circle id="star" cx="10" cy="8" r="5" fill="#ff0000"/></g></svg>')
        source.write_text(original)
        run("new", "--from-image", source, "--out", self.doc)
        source.unlink()
        self.assertLess(self.doc.stat().st_size, 1000)
        node = json.loads(run("info", "--in", self.doc, "--json"))["root"]["children"][0]
        self.assertEqual([e["id"] for e in node["svg_elements"]], ["sky", "star"])
        self.edit("--op", "set-svg path=@1 element=star attribute=fill value=#00ff00",
                  "--op", "set-svg path=@1 element=sky attribute=transform value=translate(6,0)")
        self.assertEqual(self.inspect("--point", "16,8")["rgba"], [0,255,0,255])
        run("render", "--in", self.doc, "--svg-source", "@1", "--out", source)
        self.assertEqual(source.read_text(), original.replace("#ff0000", "#00ff00").replace(
            "<g ", '<g transform="translate(6,0)" '))
        self.edit("--op", "set-svg path=@1 element=missing attribute=fill value=red", fail=True)
        self.history("--undo")
        self.assertEqual(self.inspect("--point", "10,8")["rgba"], [255,0,0,255])
        self.edit("--op", "fill-layer path=@1 rgba=1,2,3,255")
        self.edit("--op", "set-svg path=@1 element=star attribute=fill value=red", fail=True)

    def test_replay_merged_project_and_order(self):
        source = self.folder / "other.iflow"
        run("new", "--width", "16", "--height", "16", "--out", source)
        run("edit", "--project", source, "--author", "lee", "--op", "add-layer fill=1,2,3,255")
        self.edit("--op", "add-layer id=first", "--op", "add-layer id=last")
        self.edit("--author", "ada", "--op", "add-layer id=extra")
        self.edit("--author", "mo", "--op", f"merge-project file={source} id=other")
        self.edit("--author", "mo", "--op", "move-node path=@other index=1")
        source.unlink()
        self.history("--undo-author", "ada")
        nodes = json.loads(run("info", "--in", self.doc, "--json"))["root"]["children"]
        self.assertEqual([n["id"] for n in nodes], ["first", "other", "last"])
        self.assertEqual(nodes[1]["creator"], "mo")
        self.assertEqual(nodes[1]["children"][0]["creator"], "lee")

    def test_history_and_branch(self):
        self.edit("--op", "add-layer fill=12,25,45,255")
        self.edit("--op", "add-layer")
        self.assertEqual(self.history("--undo")["head"], 1)
        self.assertEqual(self.history("--redo")["head"], 2)
        self.history("--checkout", "0")
        self.assertEqual(self.inspect()["occupied"], 0)
        self.edit("--op", "add-layer")
        self.assertEqual(self.history()["revisions"][3]["parent"], 0)
        self.assertIn("@3", run("info", "--in", self.doc))
        self.history("--undo")
        run("history", "--project", self.doc, "--redo", fail=True)
        self.history("--checkout", "1")
        copy = self.folder / "branch.iflow"
        self.history("--branch", copy, "--at", "2")
        self.assertIn("@2", run("info", "--in", copy))
        replay = self.folder / "replay.gif"
        self.history("--animate", replay)
        self.assertTrue(replay.read_bytes().startswith(b"GIF89a"))
        run("ops", "--in", self.doc, "--op", "add-layer", "--out", self.doc, fail=True)
        self.doc.write_bytes(copy.read_bytes())
        self.assertIn("outside history", self.edit("--op", "add-layer", fail=True))

    def test_select_merge_trim_and_fit(self):
        self.edit("--op", "add-group id=tree", "--op", "add-layer id=leaf parent=@tree",
                  "--op", "draw-path path=@leaf d='M2 2h6v4h-6z' fill=200,0,0",
                  "--op", "set-group path=@tree offset=1,2",
                  "--op", "instance path=@tree id=copy offset=10,8 tint=0,255,0")
        self.assertEqual(self.inspect("--path", "@leaf")["bounds"], [3, 4, 6, 4])
        self.assertEqual(self.inspect("--point", "12,11")["rgba"], [0, 255, 0, 255])
        self.assertEqual(self.inspect("--region", "3,4,3,2")["occupied"], 6)
        self.assertEqual(self.inspect("--hide", "@copy")["occupied"], 24)
        self.edit("--op", "trim-canvas padding=1")
        self.assertEqual(self.inspect()["bounds"], [1, 1, 15, 10])
        self.edit("--op", "fit-canvas width=30 height=20")
        self.assertEqual(self.inspect()["bounds"], [0, 0, 30, 20])
        self.edit("--op", f'merge-project file="{self.doc}" id=other')
        self.assertEqual(self.inspect("--path", "@other")["occupied"], 192)
        self.edit("--op", f'merge-project file="{self.doc}" id=other', fail=True)

    def test_paths_brush_and_schema(self):
        schema = json.loads(run("help", "ops", "--json"))
        self.assertEqual(schema["keyframe"]["parameters"]["frames"]["max"], 10000)
        self.assertFalse(schema["add-layer"]["parameters"]["width"]["required"])
        self.assertEqual(schema["keyframe"]["parameters"]["translate"]["default"], [0, 0])
        self.assertIs(schema["draw-path"]["parameters"]["antialias"]["default"], True)
        self.assertIn("charcoal", schema["draw-brush"]["parameters"]["brush"]["values"])
        self.edit("--op", "add-layer id=ink", "--op",
                  "draw-path path=@ink d='M0 0H40V20H0Z' clip='M0 0H8V4H0Z' fill=32,40,50")
        self.assertEqual(self.inspect()["occupied"], 32)
        self.edit("--op", "drop-shadow path=@ink offset=10,5 radius=0")
        self.assertEqual(self.inspect("--point", "11,6")["rgba"], [0, 0, 0, 128])
        for style in ("pencil", "charcoal", "watercolor", "ink", "stipple"):
            self.edit("--op", f"add-layer id=brush-{style}", "--op",
                      f"draw-brush brush={style} path=@brush-{style} points=2,10;42,10 thickness=9 pressure=0,1 rgba=40,90,100")
            self.assertGreater(self.inspect("--path", "@brush-"+style)["occupied"], 0)
        self.edit("--op", "draw-path path=@ink d='M0 0H48V32H0Z' pattern=stripes ink=10,20,30")
        self.edit("--op", "draw-brush path=@ink points=1,1;4,4 pressure=1,1,1 rgba=10,20,30", fail=True)
        self.edit("--op", "draw-path path=@ink d='M0 0H40' stroke=255,0,0 dash=0,0", fail=True)
        self.edit("--op", "gradient-layer path=@ink stops=0,1,2,3;0,2,3,4", fail=True)
        run("ops", "--width", "40", "--height", "40", "--ops-json", "-", "--check",
            data='{"strokes":[{"kind":"line","points":[[0.5,0],[2,2]]}]}')

    def test_compact_shapes(self):
        rgb = [220, 145, 94]
        block = {"path": "@ink", "shapes": [
            ["rect", rgb, 0, 1, 4, 3],
            ["round-rect", rgb, 7, 2, 8, 10, 2],
            ["ellipse", rgb, 22, 10, 5, 3],
            ["circle", rgb, 38, 10, 3],
            ["poly", rgb, [[10, 18], [12, 22], [5, 21]]],
            ["line", rgb, 1, 25, 9, 27],
            ["polyline", [1, 2, 3, 90], [[5, 29], [20, 28], [32, 30]]],
        ]}
        script = [{"action": "add-layer", "id": "ink"}, block]
        self.edit("--ops-json", "-", data=json.dumps(script))
        schema = json.loads(run("help", "ops", "--json"))
        tags = {op["compact"][0]: (name, op["compact"][1:]) for name, op in schema.items()
                if "compact" in op}
        self.assertEqual(tags["rect"], ("draw-fill-rect", ["rgba", "x", "y", "width", "height"]))
        full = script[:1]
        for tag, *args in block["shapes"]:
            name, fields = tags[tag]
            full.append(dict(action=name, path="@ink", **dict(zip(fields, args))))
        ref = self.folder / "full.iflow"
        run("ops", "--width", "48", "--height", "32", "--ops-json", "-", "--out", ref,
            data=json.dumps(full))
        self.assertEqual(self.inspect("--against", ref)["changed_pixels"], 0)
        self.assertEqual(self.inspect("--point", "1,2")["rgba"], rgb + [255])
        self.assertEqual(len(self.history()["revisions"][1]["ops"]), 8)
        self.edit("--author", "ada", "--ops-json", "-",
                  data='{"path":"/0","shapes":[["rect",[2,4,6,8],0,0,4,4]]}')
        self.assertEqual(self.inspect("--point", "1,2")["rgba"], [2,4,6,8])
        self.history("--undo-author", "ada")
        self.assertEqual(self.inspect("--against", ref)["changed_pixels"], 0)

    def test_compact_path_and_brush(self):
        path = "M0 3 Q24 30 48 3 L48 32 H0 Z"
        style = dict(stops=[[0,255,0,0],[1,0,0,255]], clip="M0 0H32V32H0Z",
                     pattern="stripes", ink=[40,150,30], spacing=5)
        points = [[2,1],[14,13],[45,5]]
        brush = dict(brush="ink", thickness=5, pressure=[0.1,1,0.3],texture=0.4)
        rgb = [240,175,35]
        layer = dict(action="add-layer",id="ink")
        block = dict(path="@ink",shapes=[["path",path,style],["brush",rgb,points,brush]])
        self.edit("--ops-json","-",data=json.dumps([layer,block]))
        ref = self.folder / "paint.iflow"
        full = [layer,dict(action="draw-path",path="@ink",d=path,**style),
                dict(action="draw-brush",path="@ink",rgba=rgb,points=points,**brush)]
        run("ops","--width","48","--height","32","--ops-json","-","--out",ref,data=json.dumps(full))
        self.assertEqual(self.inspect("--against",ref)["changed_pixels"],0)
        for extra in (dict(action="emit"),dict(path="@other"),dict(d="M0 0"),dict(target="mask"),
                      dict(unknown=1),dict(stops=[[0,44,21,30],[0,22,42,0]])):
            bad = ["path",path,dict(style,**extra)]
            err = self.edit("--ops-json","-",data=json.dumps(dict(path="@ink",shapes=[bad])),fail=True)
            self.assertIn("shapes[0]",err)
        self.assertEqual(self.inspect("--against",ref)["changed_pixels"],0)

    def test_compact_preflight(self):
        initial = self.doc.read_bytes()
        good = ["rect", [12, 40, 50], 1, 2, 3, 4]
        for shape in [[], ["file", [0,0,0]], good[:-1], good + [1], good[:-1] + [0],
                      ["circle", [0,0,256], 1, 2, 3], ["poly", [0,0,0], [[0,0],[1,1]]],
                      ["line", [0,0,0], 1.2, 3, 4, 5], ["rect", "1,2,3", 1, 2, 3, 4]]:
            script = [{"action": "add-layer", "id": "ink"}, {"path": "@ink", "shapes": [good, shape]}]
            err = self.edit("--ops-json", "-", data=json.dumps(script), fail=True)
            self.assertIn("stdin[1].shapes[1]", err)
        for block in [{"shapes": [good]}, {"path": "@ink", "shapes": []},
                      {"path": "@ink", "shapes": [good], "action": "emit"}]:
            run("ops", "--check", "--ops-json", "-", data=json.dumps(block), fail=True)
        self.assertEqual(self.doc.read_bytes(), initial)

    def test_lantern_bay_matches_recorded_operations(self):
        root = Path(__file__).resolve().parents[1]
        folder = root / "benchmarks/runs/lantern-bay"
        full = json.loads((folder / "background.json").read_text())
        artists = json.loads((folder / "results.json").read_text())["artists"]["iflow"]
        for artist in artists:
            x, y, width, height = artist["tile"]
            path = "@" + artist["id"]
            full.extend([dict(action="add-layer", id=artist["id"], width=width, height=height),
                         dict(action="set-layer", path=path, offset=[x, y])])
            for op in json.loads(artist["response"]):
                self.assertIn(op["action"], ("draw-fill-rect", "draw-fill-ellipse", "draw-fill-polygon"))
                self.assertEqual(op["path"], path)
                full.append(op)
        recorded = self.folder / "recorded.iflow"
        packed = self.folder / "packed.iflow"
        args = ("ops", "--width", "900", "--height", "540", "--ops-json")
        run(*args, "-", "--out", recorded, data=json.dumps(full))
        run(*args, root / "samples/lantern-bay.json", "--out", packed)
        diff = json.loads(run("inspect", "--in", packed, "--against", recorded))
        self.assertEqual(diff["changed_pixels"], 0)

        result = json.loads(run("edit", "--project", packed,
                                "--op", "link path=@a23 source=@a01 factor=1,0",
                                "--op", "protect path=@a23 minimum=0.9 mode=repair",
                                "--op", "set-layer path=@a01 offset=268,17"))
        self.assertEqual(result["repairs"], [{"driver":"@a01","path":"@a23","delta":[-42,0]}])
        self.assertAlmostEqual(result["visibility"]["@a23"], 2396 / 2662)

    def test_rule_schema(self):
        schema = json.loads(run("help", "ops", "--json"))
        self.assertEqual(schema["protect"]["parameters"]["distance"]["max"], 1024)
        self.assertEqual(schema["link"]["parameters"]["source"]["type"], "selector")
        run("ops", "--check", "--op", "protect path=@layer minimum=1 distance=1025", fail=True)

    def test_visibility(self):
        self.edit("--op", "add-layer id=dot width=2 height=2 fill=0,0,0,255",
                  "--op", "assign path=@dot agent=kim role=details",
                  "--op", "protect path=@dot minimum=0.9")
        initial = self.doc.read_bytes()
        self.edit("--op", "set-layer path=@dot offset=-1,0", fail=True)
        self.edit("--op", "add-layer id=fog fill=1,2,3,128", fail=True)
        self.assertEqual(initial, self.doc.read_bytes())
        self.edit("--op", "protect path=@dot minimum=0.9 mode=report",
                  "--op", "add-layer id=fog fill=1,2,3,128")
        task = self.team()["tasks"][0]
        self.assertEqual(task["agent"], "kim")
        self.assertAlmostEqual(task["visible"], 127/255)
        self.edit("--op", "set-layer path=@fog offset=0,3")
        self.assertEqual(self.team()["tasks"], [])
        self.edit("--op", "unprotect path=@dot")
        self.assertEqual(self.team()["visibility"], {})

    def team(self, **request):
        return json.loads(run("team", "--project", self.doc, "--json", "-", data=json.dumps(request)))

    def test_joint_only_and_selective_undo(self):
        self.edit("--author", "other", "--op", "add-layer id=extra")
        self.edit("--op", "add-layer id=trail width=20 height=4 fill=255,155,0,255")
        self.team(action="remember", author="artist", expect=2,
                  memory=dict(kind="decision", id="route", why="Keep it legible",
                              check=dict(type="visibility", path="@trail", minimum=0.85)))
        def tree(who, x):
            return dict(author=who, why="Plant trees", ops=[
                dict(action="add-layer", id=who, width=2, height=4, fill=[0,80,0,255]),
                dict(action="set-layer", path="@"+who, offset=[x,0])])
        parts = [tree("ada", 0), tree("sky", 34), tree("lee", 5)]
        result = self.team(action="merge", parts=parts, apply=True, expect=3)
        self.assertEqual(result["conflict"], dict(parts=[0,2], only_together=True))
        self.assertFalse(result["applied"])
        self.assertEqual(self.team()["version"], 3)
        parts[2]["ops"][1]["offset"] = [21,0]
        self.assertTrue(self.team(action="merge", parts=parts)["ok"])
        self.assertEqual(self.team()["version"], 3)
        self.team(action="merge", parts=parts, apply=True, expect=3)
        move = lambda who, path, x: dict(author=who, why="clear trail",
            ops=[dict(action="set-layer", path="@"+path, offset=[x,0])])
        pair = [move("road", "trail", 1), move("park", "lee", 1)]
        pair[0]["ops"][0]["offset"] = [20,0]
        pair[1]["ops"][0]["offset"] = [5,0]
        # Trail would hit both lee and sky. Moving lee back would block it at the old location.
        result = self.team(action="merge", parts=pair, apply=True, expect=4)
        self.assertTrue(result["requires_joint_edit"])
        self.assertTrue(all(not p["ok"] for p in result["individual"]))
        self.assertEqual(result["head"], 5)
        self.assertEqual(self.team(action="trace", point=[5,1])["changes"][-1]["parts"][1]["author"], "park")
        self.history("--undo-author", "other")
        nodes = self.team(action="observe")["document"]["root"]["children"]
        self.assertEqual([n["creator"] for n in nodes][-3:], ["ada","sky","lee"])
        self.history("--undo-author", "park")
        self.assertEqual(self.team()["checks"]["route"]["visible"], 0.9)

    def test_council_and_lookout(self):
        import sys
        sys.path.insert(0, str(Path.cwd()))
        from tools.council import negotiate
        self.edit("--op", "add-layer id=trail width=20 height=4 fill=255,155,0,255",
                  "--op", "assign path=@trail agent=keeper role=road")
        self.team(action="remember", expect=1, author="artist", memory=dict(
            id="route", kind="decision", why="Travel", check=dict(type="visibility", path="@trail", minimum=0.88)))
        def alternative(x):
            return dict(why="Cactus", ops=[dict(action="add-layer", id="plant", width=2, height=4,
                        fill=[0,80,0,255]),dict(action="set-layer", path="@plant", offset=[x,0])])
        offers = [dict(author="lee", choices=[alternative(3),alternative(0)])]
        def botanist(view):
            if view["round"] == 0:
                return (0, "Move the cactus to the edge")
        result = negotiate(self.doc, offers, {"ada":botanist}, expect=2, publish=True)
        self.assertEqual(len(result["transcript"]), 2)
        self.assertTrue(result["accepted"])
        self.assertEqual(self.team()["checks"]["route"]["visible"], 0.9)
        subprocess.run([sys.executable, "-m", "tools.habitat", "--project", self.doc, "--author",
                        "keeper", "--lookout"], check=True, capture_output=True)
        self.assertEqual(self.team()["checks"]["route"]["visible"], 1)
        self.assertEqual(self.team(action="observe")["events"][2]["signal"]["objections"][0]["reviewer"], "ada")

    def test_exhibit_and_harbor_replay(self):
        import gzip
        import re
        sys.path.insert(0, str(Path.cwd()))
        from benchmarks.harbor import advance, HERE
        from benchmarks.harbor_compare import measure
        from tools.exhibit import frames, export
        self.edit("--op", "add-layer id=road")
        self.team(action="remember", author="artist", expect=1, memory=dict(
            id="road", kind="decision", why="Preserve the pass",
            check=dict(type="visibility", path="@road", minimum=0)))
        self.team(action="signal", author="editor", signal=dict(kind="review",
                  objections=[dict(reviewer="ada", why="Leave space")]))
        path=self.folder/"history.html"
        export(path, dict(title="Road", frames=list(frames(self.doc))))
        payload = re.search(r"atob\('([A-Za-z0-9+/=]+)'\)", path.read_text()).group(1)
        data = json.loads(gzip.decompress(base64.b64decode(payload)))["frames"]
        self.assertEqual([f["revision"] for f in data], [0,1,2,3])
        self.assertEqual(data[2]["events"]["road"][0]["why"], "Preserve the pass")
        self.assertEqual(data[3]["detail"], "ada: Leave space")
        artists=json.loads((HERE/"artists.json").read_text())
        state=dict(hour=0, exchanges=0, plots=[{} for _ in range(100)])
        for _ in range(168):
            advance(state, artists, 37)
            if state["hour"]==72:
                self.assertEqual(sum(p["built"] for p in state["plots"]),60)
                copy=json.loads(json.dumps(state))
            if state["hour"]==73:
                self.assertTrue(all(p["agent"].startswith("B") for p in state["plots"]))
        for _ in range(96):
            advance(copy, artists, 37)
        self.assertEqual(state, copy)
        self.assertEqual(len({p["use"] for p in state["plots"]}), 8)
        self.assertEqual(measure(json.loads((HERE/"choices.json").read_text())),
                         json.loads((HERE/"scores.json").read_text()))

    def test_merge_guardrails(self):
        part = dict(author="kim", why="Test", ops=[dict(action="add-layer", id="test")])
        def reject(**args):
            return run("team", "--project", self.doc, "--json", "-", fail=True,
                       data=json.dumps(dict(action="merge", parts=[part], apply=True, **args)))
        self.assertIn("expect", reject())
        self.assertIn("Stale", reject(expect=4))
        part["ops"] = [dict(action="merge-project", file="bad.iflow", id="bad")]
        self.assertIn("File access", reject(expect=0))
        part["ops"] = [dict(action="set-layer", path="/0", offset=[1,0])]
        self.assertIn("stable", reject(expect=0))

    def test_cocodona_decisions(self):
        run("ops", "--width", "1440", "--height", "900", "--ops-json", "samples/cocodona.json",
            "--out", self.doc)
        memories = json.loads(Path("samples/cocodona-memory.json").read_text())
        for i, memory in enumerate(memories):
            result = self.team(action="remember", expect=i, author="artist", memory=memory)
            self.assertTrue(result["checks"][memory["id"]]["pass"])
        for name, op in [("landscape", "add-layer id=runner"),
                         ("sandstone", "fill-layer path=@trail rgba=255,55,22,255")]:
            self.assertIn(name, self.edit("--op", op, fail=True))
        self.assertEqual(self.team()["version"], 2)
        self.team(action="remember", expect=2, author="editor",
                  memory=dict(kind="retire", id="landscape", why="New brief"))
        self.assertNotIn("landscape", self.team()["knowledge"])
        self.history("--undo-author", "editor")
        self.assertIn("landscape", self.team(action="observe", after=2)["knowledge"])
        self.history("--checkout", "0")
        self.assertFalse(self.team()["knowledge"])

    def test_teach_and_reuse(self):
        self.edit("--op", "add-layer id=sky")
        recipe = dict(id="star", kind="technique", why="Clear night sky", limits="Small scales",
                      parameters=dict(ink=[255,255,0], x=4), shapes=[["circle","$ink","$x",6,3]])
        for version, author in [(1, "ada"), (2, "lee")]:
            recipe["parameters"]["x"] = version
            self.team(action="remember", expect=version, author=author, memory=recipe)
        result = self.team(action="recall", id="star", path="@sky", parameters=dict(ink=[0,0,255]))
        self.assertEqual(result["source"]["author"], "lee")
        self.edit("--ops-json", "-", data=json.dumps(result["ops"]))
        self.assertEqual(self.inspect("--point", "2,6")["rgba"], [0,0,255,255])
        self.history("--undo-author", "lee")
        self.assertEqual(self.team()["knowledge"]["star"]["author"], "ada")

    def test_reactive_layers(self):
        self.edit("--op", "add-layer id=sun", "--op", "add-layer id=shade", "--op", "add-layer id=echo",
                  "--op", "assign path=/1 agent=lee role=lighting",
                  "--op", "link path=/1 source=/0 factor=-1,0 light=-0.05",
                  "--op", "link path=@echo source=@shade factor=2,0 opacity=1")
        self.edit("--author", "ada", "--op", "set-layer path=@sun offset=4,10")
        self.assertEqual(self.team()["rules"]["@shade"]["owner"]["agent"], "lee")
        def nodes(project):
            return json.loads(run("info", "--in", project, "--json"))["root"]["children"]
        self.assertEqual(nodes(self.doc)[2]["offset"], [-8, 0])
        self.assertAlmostEqual(nodes(self.doc)[2]["opacity"], .5)
        self.edit("--op", "link path=@sun source=@echo", fail=True)
        self.edit("--op", "delete-node path=@sun", fail=True)
        copy = self.folder / "copy.iflow"
        run("ops", "--in", self.doc, "--op", "keyframe path=@sun translate=3,0 frames=3",
            "--animate", self.folder / "linked.gif", "--out", copy)
        self.assertEqual(nodes(copy)[2]["offset"], [-14, 0])
        self.history("--undo-author", "ada")
        self.assertEqual(nodes(self.doc)[2]["offset"], [0, 0])
        self.edit("--op", "unlink path=@shade", "--op", "delete-node path=@sun")

    def test_trace_point_and_branch(self):
        self.edit("--author", "ada", "--op", "add-layer id=sun",
                  "--op", "add-layer id=light width=1 height=1 fill=255,230,90,255",
                  "--op", "link path=@light source=@sun")
        self.edit("--author", "lee", "--op", "set-layer path=@sun offset=5,5")
        self.edit("--author", "kim", "--op", "add-layer id=box fill=0,0,0,255")
        def trace():
            return self.team(action="trace", point=[5,5])
        t = trace()
        self.assertEqual([h["changes_without"] for h in t["hits"]], [True, False])
        self.assertEqual(t["dependencies"]["@sun"]["creator"], "ada")
        self.assertEqual([v["author"] for v in t["changes"]], ["lee", "kim"])
        self.history("--undo")
        self.assertEqual(trace()["rgba"], [255,230,90,255])
        self.history("--undo-author", "lee")
        self.assertTrue(trace()["changes"][0]["undone"])
        self.assertEqual(trace()["changes"][-1]["removed"], [2])

    def test_parallel_design_and_owner_dispatch(self):
        def proposal(i):
            return dict(id=f"design{i}", slot=str(i%2), author=f"worker{i}", role="gardener",
                        size=[4,4], positions=[[i%2*4,0]], score=i,
                        shapes=[["rect",[0,i,0],0,0,4,4]])
        result = combine(self.doc, [proposal(i) for i in range(10)])
        self.assertEqual([b["author"] for b in result["batches"]], ["worker8", "worker9"])
        self.edit("--op", "protect path=@design8 minimum=1 mode=report",
                  "--op", "add-layer id=flood width=4 height=4 fill=40,90,180,255")
        def worker(task):
            self.assertEqual(task["agent"], "worker8")
            return dict(size=[3,3], positions=[[3,0],[12,0]], shapes=[["rect",[9,8,7],0,0,3,3]])
        repaired = dispatch(self.doc, {"worker8":worker}, avoid=["@design9"])
        self.assertEqual(repaired["remaining"], [])
        self.assertEqual(self.inspect("--point","12,0")["rgba"], [9,8,7,255])
        self.assertEqual(self.history()["revisions"][-1]["author"], "worker8")
        self.assertEqual(dispatch(self.doc, {"worker8":worker})["batches"], [])

    def test_anchor_attachments(self):
        self.edit("--op","add-group id=boat","--op","set-group path=@boat offset=10,4",
                  "--op","add-layer parent=@boat id=hull width=12 height=4",
                  "--op","add-layer id=sail width=4 height=6",
                  "--op","attach path=@sail source=@hull at=0.5,0 anchor=0.5,1 gap=0,-1")
        def offset():
            return self.team(action="observe")["document"]["root"]["children"][1]["offset"]
        self.assertEqual(offset(), [14,-3])
        self.edit("--op","resize-layer path=@hull width=20 height=4")
        self.assertEqual(offset(), [18,-3])
        self.edit("--op","set-transform path=@boat rotate=90")
        self.assertEqual(offset(), [8,7])
        self.edit("--op","link path=@hull source=@sail",fail=True)
        self.edit("--op","attach path=@sail source=@hull at=0,2",fail=True)
        self.history("--undo")
        self.assertEqual(offset(), [18,-3])

    def test_observe_and_preview(self):
        self.edit("--author", "sky", "--op", "add-layer id=sun width=4 height=4 fill=1,2,3,255",
                  "--op", "add-layer id=reflection width=4 height=4 fill=9,8,7,255",
                  "--op", "set-layer path=@reflection offset=0,8",
                  "--op", "link path=@reflection source=@sun", "--op", "protect path=@reflection minimum=1 mode=report")
        self.team(action="presence", author="lee", intent="moving the sun")
        old = self.doc.read_bytes()
        ops = [dict(action="set-layer", path="@sun", offset=[46,0])]
        preview = self.team(action="preview", author="lee", ops=ops, expect=1)
        self.assertEqual(preview["before"]["visibility"]["@reflection"], 1)
        self.assertEqual(preview["visibility"]["@reflection"], .5)
        self.assertIn("/@reflection/offset/0", [p["path"] for p in preview["nodes"]])
        self.assertEqual(self.doc.read_bytes(), old)
        self.assertEqual(len(self.history()["revisions"]), 2)
        change = json.loads(self.edit("--author","lee","--ops-json","-",data=json.dumps(ops)))
        self.assertEqual(change["feedback"]["changed_pixels"], preview["impact"]["changed_pixels"])
        self.team(action="signal", author="weather", signal=dict(kind="storm", level=12))
        view = self.team(action="observe", after=1)
        self.assertEqual(view["peers"]["lee"]["intent"], "moving the sun")
        self.assertEqual([e["author"] for e in view["events"]], ["lee","weather"])
        self.assertEqual(view["events"][-1]["signal"]["level"], 12)
        self.assertEqual(view["opportunities"][0]["kind"], "repair")
        self.team(action="presence", author="lee", intent="")
        self.history("--undo")
        reset = self.team(action="observe", after=3)
        self.assertTrue(reset["reset"])
        self.assertFalse(reset["peers"])
        self.assertFalse(any("signal" in e for e in reset["events"]))
        bad = dict(action="preview", ops=[dict(action="import-image",path="@sun",file="no.png")])
        self.assertIn("File access",run("team","--project",self.doc,"--json","-",data=json.dumps(bad),fail=True))

    def test_independent_workers(self):
        def tick(author):
            return json.loads(subprocess.check_output(
                [sys.executable, "-m", "tools.habitat", "--author", author, "--project", self.doc],
                cwd=BIN.parents[2], timeout=30))
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            self.assertEqual(sorted(r["head"] for r in pool.map(tick, ["ada","lee"])), [1,2])
        self.team(action="signal", author="weather", signal={"kind":"storm"})
        self.assertEqual(tick("ada")["tick"], 1)
        self.assertEqual(tick("lee")["tick"], 1)
        def petals():
            nodes=self.team(action="observe")["document"]["root"]["children"]
            return [n["opacity"] for n in nodes if n["name"]=="Blossom"]
        for alpha in petals():
            self.assertAlmostEqual(alpha, .22)
        self.history("--undo-author","weather")
        self.assertNotIn("signal",str(self.team(action="observe",after=3)["events"]))
        tick("ada")
        tick("lee")
        self.assertEqual(petals(), [1,1])
        self.assertFalse(self.team(action="observe")["peers"])

    def test_worker_selects_safe_alternative(self):
        self.edit("--op","add-layer id=tree width=3 height=3 fill=1,2,3,255",
                  "--op","protect path=@tree minimum=1 mode=report")
        policy=self.folder/"artist"
        policy.write_text("""#!/usr/bin/env python3
import sys,json
view=json.load(sys.stdin)
print(json.dumps({"choices":[[dict(action='set-layer',path='@tree',offset=[n,0])] for n in (-2,4)]}))
""")
        policy.chmod(0o755)
        r=json.loads(subprocess.check_output(
            [sys.executable,"-m","tools.habitat","--author","lee","--project",self.doc,"--policy",policy],
            cwd=BIN.parents[2],timeout=30))
        self.assertEqual(r["winner"],1)
        self.assertEqual(self.inspect()["bounds"],[4,0,3,3])
        self.assertEqual(self.history()["head"],2)

    def test_svg_backend(self):
        svg = self.folder/"garden.svg"
        script = [
            dict(action="add-group", id="scene", name='A & "B"'),
            dict(action="set-group", path="@scene", offset=[4,1], opacity=.5),
            dict(action="add-layer", parent="@scene", id="sky"),
            dict(action="gradient-layer",path="@sky",stops=[[0,20,30,40],[1,50,60,70]]),
            dict(action="add-layer", id="moon"),
            dict(path="@moon",shapes=[["circle",[255,200,150,128],10,10,3],
                                      ["poly",[10,20,30],[[1,1],[9,1],[5,7]]]]),
            dict(action="draw-path",path="@moon",d="M0 0L10 20",stroke=[1,2,3],dash=[2,3]),
            dict(action="attach",path="@moon",source="@sky",gap=[1,0])]
        run("ops","--width","48","--height","32","--ops-json","-","--out",self.doc,
            "--render",svg,"--svg-strict",data=json.dumps(script))
        root = ET.parse(svg)
        group = root.find(".//*[@id='layer-scene']")
        self.assertEqual(group.attrib["data-name"], 'A & "B"')
        self.assertEqual(group.attrib["opacity"], "0.5")
        self.assertEqual(root.find(".//*[@id='layer-moon']").attrib["transform"], "matrix(1 0 0 1 5 1)")
        self.assertEqual(root.find(".//{*}circle").attrib["r"], "3")
        self.assertEqual(root.find(".//{*}path").attrib["stroke-dasharray"], "2,3")
        self.assertEqual(len(root.findall(".//{*}stop")), 2)
        self.assertEqual(root.findall(".//{*}image"), [])
        saved=svg.read_bytes()
        run("render","--in",self.doc,"--out",svg,"--svg-strict")
        self.assertEqual(svg.read_bytes(),saved)
        self.edit("--op","set-pixel path=@moon x=1 y=1 rgba=1,2,3,255")
        self.assertIn("@moon",run("render","--in",self.doc,"--out",svg,"--svg-strict",fail=True))
        self.assertEqual(svg.read_bytes(),saved)
        run("render","--in",self.doc,"--out",svg)
        self.assertEqual(len(ET.parse(svg).findall(".//{*}image")),1)
        self.assertIn("data:image/png;base64,iVBOR",svg.read_text())
        self.assertIn("<linearGradient",svg.read_text())
        self.history("--undo")
        run("render","--in",self.doc,"--out",svg,"--svg-strict")
        self.assertEqual(svg.read_bytes(),saved)

    def test_export_sanitizes_imported_geometry(self):
        source=self.folder/"source.svg"
        source.write_text('<svg width="12" height="8" onload="bad()"><defs><script/></defs>'
                          '<circle id="sun" onclick="bad()" cx="4" cy="4" r="3" fill="red"/></svg>')
        out=self.folder/"edited.svg"
        run("new","--from-image",source,"--out",self.doc)
        self.edit("--op","set-svg path=@1 element=sun attribute=fill value=blue")
        run("render","--in",self.doc,"--out",out,"--svg-strict")
        self.assertNotIn("bad()",out.read_text())
        self.assertNotIn("script",out.read_text())
        self.assertEqual(ET.parse(out).find(".//{*}circle").attrib["fill"],"rgb(0,0,255)")

    def test_drawing_retention(self):
        def content():
            return [n["content"] for n in self.team(action="observe")["document"]["root"]["children"]]
        self.edit("--op","add-layer id=sky","--op","gradient-layer path=@sky",
                  "--op","draw-path path=@sky d='M1 2L3 4L4 3Z' fill=50,60,70",
                  "--op","duplicate-node path=@sky id=copy")
        self.assertEqual(content(), ["drawing","drawing"])
        self.edit("--op","set-pixel path=@copy x=0 y=0 rgba=0,0,0,255")
        self.assertEqual(content(), ["drawing","raster"])
        self.history("--undo")
        self.assertEqual(content(), ["drawing","drawing"])

    def test_negotiate(self):
        def bid(name, *positions, **kw):
            return dict(id=name, author=name, size=[10, 10], positions=positions, **kw)
        bids = [bid("a", [0, 0], [10, 0]), bid("b", [0, 0]),
                bid("c", [20, 0], slot="roof", score=20), bid("d", [20, 0], slot="roof", score=80)]
        result = self.team(action="plan", offers=bids)
        self.assertEqual(result["rejected"], ["c"])
        self.assertEqual(result["placements"][0]["offset"], [10, 0])
        self.assertEqual(result["version"], 0)
        self.edit("--op", "add-layer id=tree width=10 height=10 fill=1,2,3,255")
        run("reserve", "--project", self.doc, "--author", "c", "--region", "20,0,10,10")
        result = self.team(action="plan", offers=bids, avoid=["@tree"])
        self.assertEqual(result["rejected"], ["b", "d"])

    def test_mcp(self):
        def call(name, **arguments):
            return ("tools/call", {"name": name, "arguments": arguments})
        messages = [
            ("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                            "clientInfo": {"name": "test", "version": "1"}}),
            ("notifications/initialized", {}), ("tools/list", {}),
            call("edit", ops=[{"action": "add-layer", "id": "paper"}], expect=0),
            call("inspect", thumbnail=True, size=20), call("info"),
            call("edit", ops=[{"action": "emit", "file": str(self.folder / "bad.png")}]),
            call("navigate", action="undo", expect=1),
            call("reserve", region=[0,0,8,8], author="ada", ttl=60),
            call("inspect", spatial=True, point=[2,2]),
            call("edit", ops=[{"action": "add-layer", "fill": [1,2,3,255]}], author="lee"),
            call("reserve", release=1, author="ada"),
            call("edit", ops=[{"action": "add-layer", "id": "moon"}], author="lee"),
            call("navigate", action="undo-author", target="lee", expect=3),
            call("edit", ops=[{"action": "add-layer", "id": "ink"},
                              {"path": "@ink", "shapes": [["circle", [1,2,3], 10,10,3]]}]),
            call("edit", ops={"path": "@ink", "shapes": [["rect", [1,2,3], 0,0,2,2]]}),
            call("edit", ops={"path": "@ink", "shapes": [["emit", "bad.png"]]}),
            call("svg", strict=True),
            call("team",action="preview",ops=[dict(action="set-layer",path="@ink",offset=[1,2])]),
            call("team",action="counterfactual",path="@ink",thumbnail=True),
            call("team",action="studio")]
        data = "".join(json.dumps(dict(jsonrpc="2.0", method=m, params=p,
                                       **({} if i == 1 else {"id": i})))+"\n"
                       for i, (m, p) in enumerate(messages))
        lines = run("mcp", "--project", self.doc, data=data).splitlines()
        replies = {r["id"]: r["result"] for r in map(json.loads, lines)}
        self.assertEqual(len(lines), 20)
        self.assertEqual(len(replies[2]["tools"]), 9)
        self.assertEqual(replies[3]["structuredContent"]["version"], 1)
        self.assertEqual([c["type"] for c in replies[3]["content"]], ["image"]*3 + ["text"])
        self.assertTrue(base64.b64decode(replies[4]["content"][0]["data"]).startswith(b"\x89PNG"))
        self.assertEqual(replies[5]["structuredContent"]["document"]["root"]["children"][0]["id"], "paper")
        self.assertTrue(replies[6]["isError"])
        self.assertFalse((self.folder / "bad.png").exists())
        self.assertEqual(replies[7]["structuredContent"]["head"], 0)
        self.assertEqual(replies[8]["structuredContent"]["reservations"][0]["author"], "ada")
        self.assertEqual(replies[9]["structuredContent"]["inspection"]["largest_empty"], [8,0,40,32])
        self.assertTrue(replies[10]["isError"])
        self.assertEqual(replies[11]["structuredContent"]["reservations"], [])
        self.assertEqual(replies[13]["structuredContent"]["feedback"]["diff"], 2)
        self.assertEqual(self.history()["revisions"][3]["removed"], [2])
        self.assertTrue(replies[14]["structuredContent"]["feedback"]["changed_pixels"])
        self.assertEqual(replies[15]["structuredContent"]["feedback"]["changed_pixels"], 4)
        self.assertTrue(replies[16]["isError"])
        ET.fromstring(replies[17]["structuredContent"]["svg"])
        self.assertIn("impact",replies[18]["structuredContent"])
        self.assertEqual([c["type"] for c in replies[19]["content"]], ["image","image","text"])
        self.assertEqual(replies[19]["structuredContent"]["comparison"]["without"]["png"],1)
        self.assertIn("supply",replies[20]["structuredContent"]["studio"])

    def test_viewer(self):
        with subprocess.Popen([BIN, "serve", "--project", self.doc, "--port", "0"],
                              stdout=subprocess.PIPE, text=True) as process:
            try:
                url = process.stdout.readline().strip()
                def get(endpoint):
                    with urllib.request.urlopen(url+endpoint, timeout=10) as response:
                        return response.read()
                before = json.loads(get("status"))
                self.edit("--op", "add-layer id=ink fill=10,20,30,255")
                after = json.loads(get("status"))
                self.assertNotEqual(before["stamp"], after["stamp"])
                self.assertEqual(len(after["timeline"]), 2)
                self.assertEqual(after["timeline"][-1][3], 48*32)
                self.assertTrue(get("feedback?revision=1&kind=diff").startswith(b"\x89PNG"))
                with self.assertRaises(urllib.error.HTTPError) as error:
                    get("feedback?revision=1&kind=../index")
                error.exception.close()
                run("reserve", "--project", self.doc, "--region", "0,0,2,2")
                self.assertEqual(json.loads(get("status"))["reservations"][0]["region"], [0,0,2,2])
                self.assertEqual(get("image?hide=@ink"), get("image?revision=0"))
                self.assertNotEqual(get("image"), get("image?revision=0"))
                self.assertEqual(get("image"), get("image?revision=1"))
                with self.assertRaises(urllib.error.HTTPError) as error:
                    get("image?revision=../../missing")
                error.exception.close()
            finally:
                process.terminate()


if __name__ == "__main__":
    unittest.main()
