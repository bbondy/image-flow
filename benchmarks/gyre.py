"""One hundred deterministic artists, a single school of koi and a second pass."""

import argparse
import json
import math
from pathlib import Path
import random
from time import monotonic

from tools.ensemble import cli, edit, parallel, team

W, H = 900, 650
INK = [7, 30, 44]
CREAM = [255, 238, 198]
CORAL = [240, 84, 40]
GOLD = [255, 182, 66]


def path(layer, sid, d, fill=None, stroke=None, width=1):
    op = dict(action="draw-path", path="@" + layer, sid=sid, d=d)
    if fill:
        op["fill"] = fill
    if stroke:
        op.update(stroke=stroke, stroke_width=width, cap="round")
    return op


def pond():
    yield dict(action="add-layer", id="pond", name="Deep jade")
    yield dict(
        action="gradient-layer",
        path="@pond",
        type="radial",
        center=[460, 300],
        radius=520,
        **{"from": [27, 99, 104], "to": [4, 22, 36]},
    )
    rng = random.Random(607)
    for i in range(95):
        r = rng.randint(42, 450)
        a = rng.random() * 6.28
        pts = [
            (450 + 1.22 * r * math.cos(a + t), 325 + r * math.sin(a + t)) for t in (0, 0.26, 0.52, 0.78)
        ]
        d = "M%.1f %.1f C%.1f %.1f %.1f %.1f %.1f %.1f" % sum(pts, ())
        yield path(
            "pond",
            f"flow{i}",
            d,
            stroke=[119, 215, 193, rng.randint(10, 40)],
            width=rng.choice([0.8, 1, 2]),
        )
    for i in range(200):
        x, y = rng.randrange(W), rng.randrange(H)
        yield dict(
            action="draw-circle",
            path="@pond",
            cx=x,
            cy=y,
            radius=rng.choice([1, 1, 1, 2, 3]),
            rgba=[156, 222, 197, rng.randrange(15, 75)],
        )
    for layer in ("shade", "shoal", "lilies"):
        yield dict(action="add-layer", id=layer, name=layer.title())
    for i, (x, y, r) in enumerate(
        [
            (18, 54, 67),
            (117, 25, 53),
            (67, 136, 43),
            (182, 6, 33),
            (7, 212, 27),
            (833, 627, 79),
            (760, 646, 48),
            (895, 506, 60),
            (818, 524, 30),
            (32, 625, 41),
            (878, 35, 45),
            (808, 6, 24),
        ]
    ):

        def point(t, s=1):
            angle = i * 4.1 + t
            return f"{x+r*s*math.cos(angle):.1f} {y+r*s*math.sin(angle):.1f}"

        d = f"M{x} {y} L{point(.2)} "
        for j in range(1, 10):
            a = 0.2 + 0.66 * j
            d += f"Q{point(a-.33,1.13)} {point(a)} "
        yield path(
            "lilies",
            f"pad{i}",
            d + "Z",
            rng.choice([[35, 109, 91], [28, 85, 79], [51, 124, 97]]),
            [137, 185, 120, 130],
        )
        for j in range(1, 10):
            a = 0.66 * j
            yield path(
                "lilies",
                f"vein{i}_{j}",
                f"M{x} {y} Q{point(a-.2,.56)} {point(a,.9)}",
                stroke=[178, 211, 136, 86],
                width=0.8,
            )
    for n, (x, y, size) in enumerate([(90, 83, 42), (798, 582, 53)]):
        for j in range(24):
            a = j * 2.4
            r = size * (1 - j / 34)

            def petal(u, v):
                return f"{x+r*(u*math.cos(a)-v*math.sin(a)):.1f} {y+r*(v*math.cos(a)+u*math.sin(a)):.1f}"

            d = f"M{x} {y} Q{petal(.5,-.4)} {petal(1,0)} Q{petal(.5,.4)} {x} {y}Z"
            yield path(
                "lilies", f"petal{n}_{j}", d, [255, 155 + 3 * j, 146 + 2 * j], [255, 231, 179], 0.8
            )
        yield dict(action="draw-fill-circle", path="@lilies", cx=x, cy=y, radius=7, rgba=GOLD)


def koi(i):
    rng = random.Random(2401 + i)
    # Stagger adjacent rings and let a few fish turn across the current.
    ring = next(j for j, n in enumerate([6, 18, 37, 64, 100]) if i < n)
    count = [6, 12, 19, 27, 36][ring]
    a = i * math.tau / count + ring * 1.1 + rng.uniform(-0.038, 0.038)
    r = [53, 110, 168, 223, 282][ring] + rng.uniform(-10, 10)
    x, y = 455 + 1.29 * r * math.cos(a), 325 + r * math.sin(a)
    angle = math.atan2(math.cos(a), -1.29 * math.sin(a)) + rng.uniform(-0.46, 0.46)
    scale = rng.uniform(0.65, 1.04) * (1.3 if ring in (1, 2) else 1)
    bend = rng.choice([-1, 1])
    fish = f"koi{i:02}"

    def draw(part, raw, fill, stroke=None, width=1):
        shade = part == "shadow"
        d = ""
        for seg in raw.split():
            if "," not in seg:
                d += seg + " "
                continue
            u, v = map(float, seg.split(","))
            v *= bend
            dx = scale * (u * math.cos(angle) - v * math.sin(angle))
            dy = scale * (u * math.sin(angle) + v * math.cos(angle))
            d += f"{x+dx+3*shade:.1f} {y+dy+8*shade:.1f} "
        return path("shade" if shade else "shoal", fish + "-" + part, d, fill, stroke, width)

    body = "M 25,0 C 24,-11 5,-12 -6,-6 Q -16,-1 -23,-6 Q -17,0 -9,2 C 2,7 20,15 25,0 Z"
    colors = [CREAM, CORAL, GOLD, [160, 214, 199], [245, 129, 58]]
    color = rng.choices(colors, [39, 25, 16, 9, 11])[0]
    fin = color + [168]
    yield draw("shadow", body, [0, 15, 29, 120])
    yield draw("tail", "M -17,-3 Q -24,-14 -36,-14 Q -31,-7 -25,-5 L -36,-4 Q -27,3 -17,-3 Z", fin)
    yield draw("fin", "M 12,-3 Q 10,-17 1,-15 L 4,-6 M 12,5 Q 6,16 -2,12 L 4,4", fin)
    yield draw("body", body, color)
    yield draw("saddle", "M -9,-4 Q -3,-10 4,-8 Q 1,-1 6,6 Q 0,6 -7,2 Z", INK)
    yield draw(
        "cap", "M 11,-8 Q 17,-9 22,-5 Q 16,-4 17,2 Q 12,6 9,2 Z", CORAL if color == CREAM else CREAM
    )
    yield draw("glint", "M 21,-4 Q 13,-10 4,-7", None, [255, 253, 213, 205], 1.35)
    yield draw("eye", "M 19,-5 Q 20,-7 21,-5 Q 20,-3 19,-5 M 18,5 Q 19,3 20,5 Q 19,7 18,5", INK)


def run(root):
    root.mkdir(parents=True)
    project = root / "gyre.iflow"
    started = monotonic()
    cli("new", "--width", str(W), "--height", str(H), "--out", project)
    version = edit(project, "curator", 0, list(pond()))["version"]

    def work(kind="board", author="curator", **kw):
        nonlocal version
        reply = team(
            project, action="workspace", author=author, expect=version, work=dict(kind=kind, **kw)
        )
        version = reply["version"]
        if reply.get("applied") is False:
            raise RuntimeError(reply)
        return reply

    def frame(name):
        cli("render", "--in", project, "--out", root / (name + ".png"))

    work("object", id="school", name="Spiral of koi", paths=["@shoal"], watch=["@shade"])
    work(
        "comment",
        thread="Markings",
        body="Use dark saddles sparingly. Keep the eyes clear.",
        path="@shoal",
    )
    work("budget", amounts=dict(revisions=5, renders=12))
    work("task", id="motion", title="Check shadow alignment", watch=["@shade"], path="@shoal")
    work(
        "task", id="finish", title="Check color balance", needs=["motion"], criteria="Preserve the spiral"
    )
    artists = [f"artist{i:02}" for i in range(100)]
    work("group", id="painters", lead="curator", members=artists)
    for start in range(0, 100, 10):
        batch = parallel(
            range(start, start + 10),
            lambda i: dict(author=artists[i], why=f"Draw koi {i}", ops=list(koi(i))),
        )
        result = team(project, action="merge", parts=batch, analyze=False, apply=True, expect=version)
        if not result["applied"]:
            raise RuntimeError(result)
        version = result["version"]
    frame("school")
    work("claim", "artist01", id="motion")
    work("submit", "artist01", id="motion")
    work("complete", id="motion")
    # Move the light source. The completed task and downstream checks must reopen.
    version = edit(project, "light", version, [dict(action="set-layer", path="@shade", offset=[-5, -1])])[
        "version"
    ]
    assert work()["workspace"]["tasks"]["motion"]["state"] == "open"

    def marking(i):
        sid = f"koi{(i+1)%100:02}-saddle"
        return dict(
            action="modify-shape", path="@shoal", sid=sid, set={"fill": [CORAL, CREAM, GOLD][i % 3]}
        )

    # The artists share the same snapshot. Each changes a different neighbor's command.
    for start in range(0, 100, 10):
        parts = [
            dict(author=artists[i], why="Vary the neighboring saddle", ops=[marking(i)])
            for i in range(start, start + 10)
        ]
        result = team(project, action="merge", parts=parts, apply=True, analyze=False, expect=version)
        if not result["applied"]:
            raise RuntimeError(result)
        version = result["version"]
    frame("markings")
    work(
        "propose",
        "artist00",
        id="veil",
        why="Soften the shadows",
        ops=[dict(action="set-layer", path="@shade", opacity=0.25)],
    )
    work("review", id="veil", decision="changes", why="Retain depth under the fins")
    work(
        "revise",
        "artist00",
        id="veil",
        why="Restore contrast",
        ops=[dict(action="set-layer", path="@shade", opacity=0.78)],
    )
    work("review", id="veil", decision="approved", why="Enough separation")
    work("publish", ids=["veil"])
    focus = work("focus", "artist11", path="@shade", sid="koi11-shadow")
    assert focus["reviews"][0]["reviews"][0]["why"] == "Retain depth under the fins"
    full = work("focus", path="@shoal")
    check = full["nodes"]["@shoal"]["shapes"]
    crop = work("focus", path="@shoal", region=[398, 30, 36, 20])
    assert 0 < len(crop["nodes"]["@shoal"]["shapes"]) < len(check)
    # Two changes compete for one mark. Keep the first and move the second
    # artist to a different fish after the stale approval is rejected.
    for n in (1, 2):
        work(
            "propose",
            artists[n],
            id=f"spot{n}",
            why="Vary a saddle",
            ops=[
                dict(
                    action="modify-shape",
                    path="@shoal",
                    sid="koi04-saddle",
                    set={"fill": INK + [160 + n * 25]},
                )
            ],
        )
        work("review", id=f"spot{n}", decision="approved", why="Contrast")
    work("publish", ids=["spot1"])
    try:
        work("publish", ids=["spot2"])
    except RuntimeError as conflict:
        if "Revise first" not in str(conflict):
            raise
    else:
        raise AssertionError("Overlapping edit was published")
    work(
        "revise",
        artists[2],
        id="spot2",
        why="Move to an untouched marking",
        ops=[dict(action="modify-shape", path="@shoal", sid="koi05-saddle", set={"fill": INK + [170]})],
    )
    work("review", id="spot2", decision="approved", why="Retains the earlier detail")
    work("publish", ids=["spot2"])
    check = work("focus", path="@shoal")["nodes"]["@shoal"]["shapes"]
    count = sum("editor" in s and s["editor"] != s["creator"] for s in check)
    assert count == 100 and len({s["creator"] for s in check}) == 100
    work(
        "propose",
        "artist23",
        id="light",
        why="Soften the lilies",
        ops=[dict(action="set-layer", path="@lilies", opacity=0.91)],
    )
    frame("gyre")
    metrics = dict(
        artists=100,
        cross_author_edits=count,
        version=version,
        seconds=round(monotonic() - started, 2),
        shapes=len(check),
        focus_bytes=len(json.dumps(focus)),
        full_bytes=len(json.dumps(full)),
        region_bytes=len(json.dumps(crop)),
        conflicts_resolved=1,
        reopened=True,
    )
    (root / "metrics.json").write_text(json.dumps(metrics, indent=2) + "\n")
    (root / "compare.html").write_text(
        """<!doctype html><meta charset="utf-8"><title>Gyre · Blind review</title>
<style>body{background:#11222b;color:#fef3d8;font:16px system-ui;text-align:center}
button{background:#193440;border:none;color:inherit;width:48%;font:inherit;padding:1%;cursor:pointer}
img{display:block;width:100%;margin-bottom:12px}button:hover{background:#225a60}</style>
<h2>Which composition reads more clearly?</h2>
<button><img alt="Version A">A</button> <button><img alt="Version B">B</button><p></p>
<script>
const pair=Math.random()<.5?['school','gyre']:['gyre','school'];
document.querySelectorAll('button').forEach((button,i)=>{
  button.firstChild.src=pair[i]+'.png';
  button.onclick=()=>{
    document.querySelector('p').textContent='You chose the '+(pair[i]==='school'?'first pass.':'revised print.');
    document.querySelectorAll('button').forEach(b=>b.disabled=true);
  };
});
</script>"""
    )
    print(json.dumps(metrics))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--projects", type=Path, required=True)
    run(parser.parse_args().projects.resolve())
