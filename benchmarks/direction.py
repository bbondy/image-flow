"""Two drawing runs from one brief. Read stored answers by default."""

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from tools.director import draw_connected, prompt
from tools.ensemble import parallel

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build" / "direction"
OUT = ROOT / "benchmarks/runs/direction"
W, H = 1200, 800
PALETTE = "0:101535 1:202251 2:363573 3:67508B 4:AC6590 5:F78773 6:FFB568 7:FFDC85 8:FFF2CF 9:64D4CC 10:258C9B 11:19546C 12:D94F53 13:8B3859 14:B7D4F4 15:4462A4"
BRIEF = f"""Illustrate 'The last sky ferry', an enchanting vintage travel poster without lettering. 1200x800 canvas, origin top left, y increases downwards. An enormous, graceful luminous flying whale with fins and a forked tail carries a tiny glowing lantern village on its back above a spectacular alpine lake at twilight. Make the whale the unmistakable hero. A cliffside port awaits it below. Layer receding jagged peaks, a rich dusk sky, sparkling reflections, one or more sailing boats and a dark foreground. Surprise us with distinctive, story-rich details and a sense of scale. Aim for a finished gallery print with bold, legible silhouettes, warm windows, geometric facets and dramatic depth. No text. Use this indexed palette (index:hex): {PALETTE}."""
FORMAT = """Draw with opaque filled shapes in CANVAS coordinates. Use integer numbers. Each shape is a JSON array. [0,color,x,y,w,h] rectangle, [1,color,cx,cy,r] circle, [2,color,cx,cy,rx,ry] ellipse, [3,color,x1,y1,x2,y2,x3,y3,...] polygon of at least 3 points, [4,color,x1,y1,x2,y2] thin line. color is a palette INDEX 0 through 15. Shapes paint in order. Use only these five forms. No tools, no code, no markdown."""
SOLO = BRIEF + """
You are the only agent. Plan and draw the entire illustration yourself on a completely blank canvas. Use 30 layers ordered back to front. Start with a full canvas background. Give the whole picture meticulous detail, aiming for 12 to 24 shapes per layer, up to 720 shapes total. Allocate these freely. Return only one JSON object {"vision":"short art direction","layers":[{"role":"short subject","shapes":[...]},...]}. Complete all layers, from background to foreground, in this response.
""" + FORMAT


def ask(job):
    key, message = job
    cache = WORK / (key + ".json")
    if cache.exists():
        raise FileExistsError(cache)
    args = [
        "codex",
        "exec",
        "--ephemeral",
        "--ignore-user-config",
        "--no-read-memories",
        "--no-subagents",
        "--web-search",
        "disabled",
        "--sandbox",
        "read-only",
        "--skip-git-repo-check",
        "--effort",
        "medium",
        "--json",
        "-o",
        str(WORK / (key + ".answer")),
        "-",
    ]
    start = time.monotonic()
    with tempfile.TemporaryDirectory() as tmp:
        run = subprocess.run(
            args, cwd=tmp, input=message, text=True, capture_output=True, check=True, timeout=900
        )
    seconds = round(time.monotonic() - start, 2)
    events = [json.loads(line) for line in run.stdout.splitlines() if line.startswith("{")]
    usage = next(e["usage"] for e in events if e["type"] == "turn.completed")
    data = (WORK / (key + ".answer")).read_text().strip().removeprefix("```json").removesuffix("```")
    record = dict(prompt=message, response=json.loads(data), usage=usage, seconds=seconds)
    cache.write_text(json.dumps(record, ensure_ascii=False))
    print(key, seconds, usage, flush=True)
    return record


def start():
    WORK.mkdir(exist_ok=True, parents=True)
    scene = dict(width=W, height=H, layers=[], intentions={}, shortages={}, ideas={})
    # The recorded run used the original prompt, followed by a manually
    # specified connection map. Let a fresh director specify its own map.
    message = (
        prompt(BRIEF, scene, 30)
        + """
For each idea include an extra "needs" array of idea numbers (1-based) whose finished outlines the artist needs to see. Use [] when independent. Avoid cycles. Drawing order may differ from paint order."""
    )

    def collect(job):
        ask(job)
        if job[0] == "director":
            crew()

    parallel([("director", message), ("solo", SOLO)], collect, 2)


def artist_message(direction, i, anchors, hint="", *, budget="Use up to 24 shapes, target 12 to 24."):
    idea = direction["ideas"][i - 1]
    x, y, w, h = idea["box"]
    synopsis = "\n".join(
        f'{j}. {pitch["role"]} {pitch["box"]}' for j, pitch in enumerate(direction["ideas"], 1)
    )
    return f"""{BRIEF}
You are independent artist {i} of 30 in a team. Draw ONLY YOUR SUBJECT on a transparent layer. All other subjects are other artists' jobs. Director's vision: {direction['vision']}
Shared layer order back to front with suggested [x,y,width,height] for context:
{synopsis}
Your pitch: {idea["role"]}. {idea["pitch"]}
Work within x={x}..{x+w}, y={y}..{y+h} in global coords. Treat this as a guide. Keep adjacent parts connected. You are free to reinterpret the pitch for a better composition or invent a replacement. {hint}Already drawn connecting layers keyed by number: {json.dumps(anchors,separators=(",",":"))}
{budget} Use interesting silhouettes, integrated shading and purposeful highlights, no outline boxes. Return only a JSON object {{"role":"short actual subject","decision":"claim or reinterpret or replace","why":"one short reason","shapes":[...]}}.
{FORMAT}"""


def crew():
    direction = json.loads((WORK / "director.json").read_text())["response"]
    if len(direction["ideas"]) != 30:
        raise ValueError("Expected 30 ideas")
    links = {i: idea.pop("needs", []) for i, idea in enumerate(direction["ideas"], 1)}

    def draw(i, anchors):
        reply = ask((f"artist{i:02}", artist_message(direction, i, anchors)))
        shapes = reply["response"]["shapes"]
        geometry(shapes)
        return shapes

    start = time.monotonic()
    draw_connected(range(1, 31), links, draw)
    seconds = round(time.monotonic() - start, 2)
    (WORK / "crew-time").write_text(str(seconds))


COLORS = [list(bytes.fromhex(pair.split(":")[1])) for pair in PALETTE.split()]


def geometry(shapes):
    """Validate the tiny drawing language and crop each layer without moving any ink."""
    if not isinstance(shapes, list) or not 1 <= len(shapes) <= 720:
        raise ValueError("Expected nonempty shape list")
    coords = []
    for shape in shapes:
        if (
            not isinstance(shape, list)
            or len(shape) < 5
            or any(type(n) != int or abs(n) > 10000 for n in shape)
        ):
            raise ValueError(shape)
        kind, c, *a = shape
        if not (0 <= kind <= 4 and 0 <= c < len(COLORS)):
            raise ValueError(shape)
        if kind == 3:
            if len(a) % 2 or len(a) < 6:
                raise ValueError(shape)
            coords.extend(zip(a[::2], a[1::2]))
        elif kind == 4:
            if len(a) != 4:
                raise ValueError(shape)
            coords.extend([(a[0], a[1]), (a[2], a[3])])
        elif kind == 0:
            x, y, w, h = a
            if min(w, h) <= 0:
                raise ValueError(shape)
            coords.extend([(x, y), (x + w, y + h)])
        else:
            x, y, rx, ry = a + [a[-1]] if kind == 1 else a
            if min(rx, ry) <= 0:
                raise ValueError(shape)
            coords.extend([(x - rx, y - ry), (x + rx, y + ry)])
    xs, ys = zip(*coords)
    left, top = min(xs) - 1, min(ys) - 1
    w, h = max(xs) - left + 2, max(ys) - top + 2
    if w > 2 * W or h > 2 * H:
        raise ValueError("Layer too large")
    translated = []
    for kind, c, *a in shapes:
        for k in range(len(a) if kind in (3, 4) else 2):
            a[k] -= top if k % 2 else left
        if kind == 3:
            a = [list(zip(a[::2], a[1::2]))]
        translated.append([["rect", "circle", "ellipse", "poly", "line"][kind], COLORS[c], *a])
    return [left, top], [w, h], translated


def part(i, layer, artist):
    from tools.ensemble import tile

    try:
        offset, size, shapes = geometry(layer["shapes"])
    except (ValueError, TypeError) as error:
        raise ValueError(f"Layer {i} {layer['role']}: {error}") from error
    offer = dict(id=f"scene{i:02}", subject=layer["role"], size=size, shapes=shapes)
    return dict(author=artist, why=layer.get("why", layer["role"]), ops=tile(offer, dict(offset=offset)))


def totals(records, seconds):
    stats = {
        k: sum(item["usage"].get(k, 0) for item in records)
        for k in ("input_tokens", "cached_input_tokens", "output_tokens")
    }
    return dict(**stats, seconds=round(seconds, 2), sessions=len(records))


def bundle(plan=None):
    """Keep final drawings and resource usage, never private session transcripts."""

    def read(key):
        item = json.loads((WORK / (key + ".json")).read_text())
        return {k: item[k] for k in ("response", "usage", "seconds")}

    director = read("director")
    if plan is None:
        ideas = director["response"]["ideas"]
        plan = dict(
            order=list(range(1, 31)),
            links={str(i): idea.pop("needs", []) for i, idea in enumerate(ideas, 1)},
            hint="",
        )
    artists = [read(f"artist{i:02}") for i in range(1, 31)]
    solo = read("solo")
    return dict(
        brief=BRIEF,
        plan=plan,
        solo=solo,
        director=director,
        artists=artists,
        crew_seconds=float((WORK / "crew-time").read_text()),
    )


def project(root, run, group):
    from tools.ensemble import cli, team

    label = "crew" if group else "solo"
    p = root / (label + ".iflow")
    if p.exists():
        raise FileExistsError(p)
    cli("new", "--width", str(W), "--height", str(H), "--out", p)
    version = 0

    def event(author, **fields):
        nonlocal version
        r = team(p, action="studio", expect=version, author=author, event=fields)
        version = r["version"]
        return r["studio"]

    if group:
        design = run["director"]["response"]
        board = event("director", kind="direction", why=run["brief"], **design)
        ids = list(board["ideas"])
        ids.sort(key=lambda idea: int(idea.split("-")[1]))
        layers = [a["response"] for a in run["artists"]]
        if len(layers) != 30 or len(ids) != 30:
            raise ValueError("Expected 30 artists and 30 pitches")
        stats = totals([run["director"], *run["artists"]], run["director"]["seconds"] + run["crew_seconds"])
    else:
        design = run["solo"]["response"]
        layers = design["layers"]
        stats = totals([run["solo"]], run["solo"]["seconds"])
    parts = []
    for i, layer in enumerate(layers, 1):
        author = f"artist{i:02}" if group else "solo"
        if group:
            event(author, kind="profile", specialties=[layer["role"]], style="Twilight travel print")
            claim = ids[i - 1]
            reject = layer["decision"] == "replace"
            if reject:
                event(author, kind="decline", idea=claim, why=layer["why"])
            event(
                author,
                kind="intend",
                role=layer["role"],
                why=layer["why"],
                path=f"@scene{i:02}",
                **({} if reject else {"ideas": [claim]}),
            )
        parts.append(part(i, layer, author))
    result = team(p, action="merge", expect=version, parts=parts, analyze=False, apply=True)
    if not result["applied"]:
        raise RuntimeError(result["error"])
    if group:
        completed = team(p, action="studio")["studio"]
        if len(completed["deliveries"]) != len(layers) or completed["intentions"]:
            raise RuntimeError("Incomplete set of deliveries")
    for ext in ("svg", "png"):
        cli("render", "--in", p, "--out", root / f"{label}.{ext}")
    stats.update(
        layers=len(layers),
        shapes=sum(len(l["shapes"]) for l in layers),
        polygon_vertices=sum((len(s) - 2) // 2 for l in layers for s in l["shapes"] if s[0] == 3),
    )
    return dict(
        stats=stats,
        vision=design["vision"],
        layers=[
            dict(
                refs=run["plan"]["links"].get(str(i + 1), []) if group else [],
                role=l["role"],
                count=len(l["shapes"]),
                why=l.get("why", ""),
                idea=design["ideas"][i]["pitch"] if group else "",
                decision=l.get("decision", ""),
            )
            for i, l in enumerate(layers)
        ],
    )


def replay(root, run, out):
    root.mkdir(exist_ok=True, parents=True)
    out.mkdir(exist_ok=True, parents=True)
    results = {name: project(root, run, name == "crew") for name in ("solo", "crew")}
    for key, record in results.items():
        print(key, record["stats"], flush=True)
        record["svg"] = (root / f"{key}.svg").read_text()
        shutil.copyfile(root / f"{key}.png", out / f"{key}.png")
    if out.resolve() != OUT.resolve():
        shutil.copyfile(OUT / "index.html", out / "index.html")
    (out / "credits.js").write_text(
        "const credits=" + json.dumps(results, ensure_ascii=False, indent=2) + ";\n"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--projects", type=Path, required=True, help="Fresh directory for both layered projects"
    )
    parser.add_argument(
        "--live",
        action="store_true",
        help="Request 32 new Codex sessions instead of replaying the published drawings",
    )
    args = parser.parse_args()
    if args.projects.exists():
        parser.error("--projects must be a new directory")
    WORK = args.projects.resolve() / "answers"
    out = args.projects / "gallery"
    if args.live:
        start()
        run = bundle()
    else:
        run = json.loads((OUT / "drawings.json").read_text())
    replay(args.projects, run, out)
    if args.live:
        (out / "drawings.json").write_text(
            json.dumps(run, ensure_ascii=False, separators=(",", ":")) + "\n"
        )
