"""A directed drawing trial with seven specialist roles and a solo control."""

import json
from pathlib import Path
import subprocess
import tempfile
import time

from benchmarks.direction import BRIEF, FORMAT, W, H, ROOT, part, geometry, artist_message
from tools.director import prompt, draw_connected
from tools.ensemble import cli, parallel

WORK = ROOT / "build/atelier"
OUT = ROOT / "benchmarks/runs/atelier"
BUDGET = 36000
SCENE = dict(width=W, height=H, layers=[], intentions={}, shortages={}, ideas={})
DIRECT = (
    prompt(BRIEF, SCENE, 30)
    + """
One artist per idea, 16 shapes each. A separate layout architect will coordinate joins. Aim for elegance and originality. No tools."""
)
SOLO = BRIEF + """
You are the sole artist, planner, and editor. Draw your first complete print on a blank canvas in 30 layers, back to front, starting with a full background. Aim for 16 shapes per layer, up to 480 shapes total in this draft. Allocate freely. Use detailed polygons and artful silhouettes. You'll see the render for revisions later, up to 720 shapes in the final work. Shared output token budget for all your turns is 36000. Return only JSON {"vision":"short direction","layers":[{"role":"short subject","shapes":[...]},...]}.
""" + FORMAT


def compact(data):
    return json.dumps(data, separators=(",", ":"), ensure_ascii=False)


def ask(key, message, images=(), resume=None):
    WORK.mkdir(parents=True, exist_ok=True)
    cache = WORK / (key + ".json")
    if cache.exists():
        result = json.loads(cache.read_text())
        if result["prompt"] != message:
            raise ValueError("Prompt changed for " + key)
        return result
    args = ["codex", "exec", "--sandbox", "read-only"]
    if resume:
        args += ["resume", resume]
    else:
        args += ["--no-read-memories", "--no-subagents"]
        if key in ("layout", "director") or key.startswith("artist"):
            args += ["--ephemeral"]
    answer = WORK / (key + ".answer")
    args += [
        "--ignore-user-config",
        "--web-search",
        "disabled",
        "--skip-git-repo-check",
        "--effort",
        "medium",
        "--json",
        "-o",
        str(answer),
    ]
    for image in images:
        args += ["-i", str(image.resolve())]
    args += ["-"]
    started = time.time()
    with tempfile.TemporaryDirectory() as tmp:
        run = subprocess.run(args, cwd=tmp, input=message, text=True, capture_output=True, timeout=1200)
    if run.returncode:
        raise RuntimeError(key + " " + run.stderr[-500:])
    events = [json.loads(line) for line in run.stdout.splitlines() if line.startswith("{")]
    usage = next(e["usage"] for e in events if e["type"] == "turn.completed")
    thread = next(e["thread_id"] for e in events if e["type"] == "thread.started")
    data = answer.read_text().strip().removeprefix("```json").removesuffix("```")
    result = dict(
        prompt=message, thread=thread, usage=usage, started=started, seconds=round(time.time() - started, 2)
    )
    try:
        result["response"] = json.loads(data)
    except json.JSONDecodeError:
        cache.with_suffix(".meta").write_text(compact(result))
        raise
    tmpfile = cache.with_suffix(".tmp")
    tmpfile.write_text(compact(result))
    tmpfile.replace(cache)
    print(key, result["seconds"], "thread output", usage["output_tokens"], flush=True)
    return result


def load(key):
    return json.loads((WORK / (key + ".json")).read_text())


def layout_message(design):
    return f"""{BRIEF}
You are the layout architect. A single director chose the following 30 pitches in back-to-front order. Make the composition physically coherent before drawing. Preserve the pitches and layer order. Give the artists a concise global guide in absolute coordinates for key attachments, silhouette, depth, perspective and light. Include a dependency map of the artists who need the exact shapes of another artist. Use 1-based layer numbers. Reverse paint order is fine, but NO cycles. Keep dependencies sparse, 1 or 2 per dependent, short chains. Independent jobs need no entry. Return only JSON {{"guide":"up to 190 words","links":{{"4":[3],"7":[3,5]}}}}. No tools or markdown.
{compact(design)}"""


def plan():
    design = load("director")["response"]
    if len(design["ideas"]) != 30:
        raise ValueError("Expected 30 subjects")
    layout = ask("layout", layout_message(design))["response"]
    return design, layout


def drawing_message(design, layout, i, refs):
    return artist_message(
        design,
        i,
        refs,
        "Layout architect: " + layout["guide"] + " ",
        budget="Use up to 16 shapes, target 12 to 16, at most 130 polygon vertices total. Keep the answer under 800 tokens.",
    )


def artists():
    design, layout = plan()
    links = {int(k): v for k, v in layout["links"].items()}

    def draw(i, refs):
        message = drawing_message(design, layout, i, refs)
        layer = ask(f"artist{i:02}", message)["response"]
        geometry(layer["shapes"])
        return layer["shapes"]

    # Prioritize outlines that unblock the most other artists.
    order = sorted(range(1, 31), key=lambda i: -sum(i in refs for refs in links.values()))
    draw_connected(order, links, draw, 3)


def render(layers, path):
    ops = [op for i, l in enumerate(layers, 1) for op in part(i, l, "proof")["ops"]]
    cli("ops", "--width", str(W), "--height", str(H), "--ops-json", "-", "--render", path, data=ops)


def draft(group):
    if group == "solo":
        return load("solo")["response"]["layers"]
    return [load(f"artist{i:02}")["response"] for i in range(1, 31)]


SPECIALISTS = {
    "continuity": "Continuity editor. Look for physical gaps, intersections, awkward tangencies and floating structures. Repair a visible seam.",
    "critic": "Art critic. Locate the single weakest drawn element, and refine its design. Avoid general ornamentation.",
    "lighting": "Lighting artist. Unify light direction, cast light and broken reflections. Avoid covering important silhouettes.",
    "detail": "Detail scout. Find a quiet spot to tell a specific tiny story. Keep breathing room.",
    "composition": "Composition editor. Check the print at miniature size. Improve visual hierarchy, framing or contrast and remove distractions.",
}

EDIT_FORMAT = """
Return only JSON {"why":"one sentence on the visible problem and change","edits":[{"layer":1,"remove":[2,3],"shift":[0,5],"add":[[1,7,80,80,2]]}]}.
Layer and shape numbers are ONE-BASED in the current print. One edit per touched layer. Only layer is required per edit. Omit unused keys. remove deletes listed shape numbers. shift translates all surviving shapes of the layer by [dx,dy]. add appends shapes in absolute canvas coordinates after removal and shift. Don't empty a layer. Keep edits empty if no improvement is justified.
""" + FORMAT


def description(layers):
    return compact([dict(number=n, role=l["role"], shapes=l["shapes"]) for n, l in enumerate(layers, 1)])


def review_prompt(role, layers, prior, target, max_add):
    return f"""{BRIEF}
You are the {SPECIALISTS[role]} Inspect the attached render before editing. Other editors work independently. Propose one focused change. Use at most {max_add} added shapes and {target} output tokens. Keep the style consistent. Prior review: {prior}
{EDIT_FORMAT}
Drawing back to front: {description(layers)}"""


def solo_prompt(layers, prior, target, max_add):
    return f"""{BRIEF}
You are still the sole artist. Here is your latest rendered print. Visually inspect for weak points, awkward connections, empty or crowded areas, lighting, narrative, silhouettes and balance. Refine anything that would improve the actual artwork. You can revise all layers. Use up to {max_add} new shapes and up to {target} output tokens. Prior review: {prior}
{EDIT_FORMAT}
Current drawing: {description(layers)}"""


def public(key):
    record = load(key)
    return {k: record[k] for k in ("usage", "seconds", "response")}


def base_keys(group):
    return ["solo"] if group == "solo" else ["director", "layout"] + [f"artist{i:02}" for i in range(1, 31)]


def spent(keys):
    # This CLI reports thread totals on resume. Count each thread only once.
    latest = {}
    for key in keys:
        record = load(key)
        latest[record["thread"]] = record["usage"]["output_tokens"]
    return sum(latest.values())


def count(layers):
    return sum(len(l["shapes"]) for l in layers)


def curator_prompt(roles, proposals, remaining):
    return f"""{BRIEF}
You are the sole curator. Compare the actual attached pictures in order: the CURRENT print first and each isolated candidate on that print in this order: {compact(roles)}. Examine each change closely in its surroundings. Reject clutter, awkward overlaps, inconsistent lighting or redundant additions. Choose only compatible, convincing improvements that work together. You may reject everything. Don't combine two proposals that shift or remove from the same layer. At most {remaining} net additional shapes in total.
Return only JSON {{"accept":["role"],"why":"brief specific reasons for the choices","next":"most important remaining issue"}}. Use exact role keys. No tools or markdown.
Changes by role: {compact(proposals)}"""


def choose(layers, proposals, decision):
    from benchmarks.patches import apply

    accepted = decision["accept"]
    if (
        not isinstance(accepted, list)
        or len(set(accepted)) != len(accepted)
        or not set(accepted) <= set(proposals)
    ):
        raise ValueError("Unknown or duplicate choice")
    return apply(layers, [proposals[k] for k in accepted])


def step(group, r, layers, prior, remaining):
    from benchmarks.patches import apply

    first = WORK / f"{group}-{r-1}.png"
    render(layers, first)
    roles = list(SPECIALISTS) if group == "crew" else ["solo"]
    max_add = max(0, (720 - count(layers)) // ((3 - r) * len(roles)))
    target = max(200, (remaining // (3 - r) - 800) // len(roles))

    def propose(role):
        key = f"{role}-{r}"
        old = role + "-1" if r == 2 else "solo" if role == "solo" else None
        message = (
            solo_prompt(layers, prior, target, max_add)
            if role == "solo"
            else review_prompt(role, layers, prior, target, max_add)
        )
        result = ask(key, message, [first], load(old)["thread"] if old else None)
        return result["response"]

    proposals = dict(zip(roles, parallel(roles, propose, 3)))
    if group == "crew":
        candidates = []
        for role, proposal in proposals.items():
            image = WORK / f"{role}-{r}.png"
            render(apply(layers, [proposal]), image)
            candidates.append(image)
        decision = ask(
            f"curator-{r}",
            curator_prompt(roles, proposals, 720 - count(layers)),
            [first, *candidates],
            load("curator-1")["thread"] if r == 2 else None,
        )["response"]
    else:
        decision = dict(accept=["solo"], why=proposals["solo"]["why"], next="Final polish")
    revised = choose(layers, proposals, decision)
    (WORK / f"{group}-{r}.txt").write_text(decision["why"])
    render(revised, WORK / f"{group}-{r}.svg")
    render(revised, WORK / f"{group}-{r}.png")
    return revised, decision


def reviews(group):
    layers = draft(group)
    keys = base_keys(group)
    prior = "First review"
    for r in (1, 2):
        layers, decision = step(group, r, layers, prior, BUDGET - spent(keys))
        prior = compact(decision)
        keys.extend(f"{role}-{r}" for role in ([*SPECIALISTS, "curator"] if group == "crew" else ["solo"]))
    judge = "curator" if group == "crew" else "solo"
    prompt = f"""{BRIEF}
As the {judge}, inspect the three actual assembled renders in order: 0 original, 1 after the first review, 2 after both reviews. Pick the single best print for display. Revert if revisions made it worse. Judge overall composition, drawing quality, legibility, story and coherence over quantity of detail. Return only JSON {{"pick":0,"why":"one specific sentence"}} with pick 0, 1 or 2. No tools or markdown."""
    key = group + "-pick"
    record = ask(key, prompt, [WORK / f"{group}-{i}.png" for i in range(3)], load(judge + "-2")["thread"])
    print(group, spent(keys + [key]), record["response"], flush=True)


def capture(group):
    keys = base_keys(group)
    roles = [*SPECIALISTS, "curator"] if group == "crew" else ["solo"]
    keys.extend(f"{role}-{r}" for r in (1, 2) for role in roles)
    keys.append(group + "-pick")
    records = {key: public(key) for key in keys}
    # Store deltas so the published turns can be summed directly.
    previous = {}
    for key, record in records.items():
        thread = load(key)["thread"]
        usage = record["usage"]
        before = previous.get(thread, {})
        record["usage"] = {name: n - before.get(name, 0) for name, n in usage.items()}
        if min(record["usage"].values()) < 0:
            raise ValueError("Unexpected decrease in thread usage")
        previous[thread] = usage
    started = min(load(k)["started"] for k in keys)
    finished = max(load(k)["started"] + records[k]["seconds"] for k in keys)
    return dict(seconds=round(finished - started, 2), calls=records)


def summarize(data):
    from benchmarks.direction import totals

    calls = data["calls"]
    stats = totals(calls.values(), data["seconds"])
    stats["turns"] = stats.pop("sessions")
    return stats


def playback(data, group):
    from benchmarks.patches import apply

    calls = data["calls"]

    def reply(name):
        return calls[name]["response"]

    crew = group == "crew"
    first = [reply(f"artist{i:02}") for i in range(1, 31)] if crew else reply("solo")["layers"]
    layers = [first]
    rounds = []
    for r in (1, 2):
        proposals = {role: reply(f"{role}-{r}") for role in (SPECIALISTS if crew else ["solo"])}
        decision = reply(f"curator-{r}") if crew else dict(accept=["solo"], why=proposals["solo"]["why"])
        options = {role: apply(layers[-1], [proposal]) for role, proposal in proposals.items()}
        layers.append(choose(layers[-1], proposals, decision))
        rounds.append(dict(options=options, proposals=proposals, decision=decision))
    picked = reply(group + "-pick")
    if type(picked["pick"]) != int or picked["pick"] not in range(3):
        raise ValueError("Unknown stage")
    return layers, rounds, picked


def project(root, group, layers, pick, *, authors=None):
    from tools.ensemble import edit, team

    p = root / f"{group}.iflow"
    if p.exists():
        raise FileExistsError(p)
    cli("new", "--width", str(W), "--height", str(H), "--out", p)
    parts = [part(i, l, f"artist{i:02}" if group == "crew" else "solo") for i, l in enumerate(layers[0], 1)]
    result = team(p, action="merge", expect=0, parts=parts, apply=True, analyze=False)
    if not result["applied"]:
        raise ValueError(result["error"])
    for index in range(pick):
        ops = []
        for i, (prev, new) in enumerate(zip(layers[index], layers[index + 1]), 1):
            if prev == new:
                continue
            # Replace the ink in place. Keep the original layer ID and z order.
            create, move, draw = part(i, new, group)["ops"]
            path = move["path"]
            ops.extend(
                [
                    dict(action="fill-layer", path=path, rgba=[0, 0, 0, 0]),
                    dict(action="resize-layer", path=path, width=create["width"], height=create["height"]),
                    move,
                    draw,
                ]
            )
        if ops:
            author = authors[index] if authors else ("curator" if group == "crew" else "solo")
            edit(p, author, team(p)["version"], ops)
    cli("render", "--in", p, "--out", root / f"{group}.png")
    proof = root / f"{group}-proof.png"
    render(layers[pick], proof)
    if (root / f"{group}.png").read_bytes() != proof.read_bytes():
        raise ValueError("Published project differs from selected proof")
    proof.unlink()


def focus(before, after):
    """Frame only the ink that changed, with room to see the surrounding drawing."""
    shapes = []
    for a, b in zip(before, after):
        for src, other in ((a, b), (b, a)):
            shapes.extend(s for s in src["shapes"] if s not in other["shapes"])
    if not shapes:
        return None
    (x, y), (w, h), _ = geometry(shapes)
    size = min(400, max(50, round(max(w / 3, h / 2) * 1.7)))
    width, height = size * 3, size * 2
    return [
        max(0, min(W - width, x + (w - width) // 2)),
        max(0, min(H - height, y + (h - height) // 2)),
        width,
        height,
    ]


def svg_encoder(path, bank):
    """Share identical rendered layers across an offline comparison."""
    from xml.etree import ElementTree as xml

    xml.register_namespace("", "http://www.w3.org/2000/svg")

    def frame(layers):
        render(layers, path)
        groups = [xml.tostring(g, encoding="unicode") for g in xml.parse(path).getroot()]
        if len(groups) != len(layers):
            raise ValueError("Expected one SVG group per layer")
        return [bank.setdefault(g, len(bank)) for g in groups]

    return frame


def gallery(root, record, out):
    import shutil

    root.mkdir(exist_ok=True, parents=True)
    out.mkdir(exist_ok=True, parents=True)
    bank = {}
    frame = svg_encoder(root / "proof.svg", bank)
    result = {}
    for group in ("solo", "crew"):
        data = record[group]
        stages, rounds, picked = playback(data, group)
        project(root, group, stages, picked["pick"])
        shutil.copyfile(root / f"{group}.png", out / f"{group}.png")
        history = []
        for i, r in enumerate(rounds):
            options = (
                {
                    role: dict(
                        why=r["proposals"][role]["why"],
                        frame=frame(candidate),
                        focus=focus(stages[i], candidate),
                    )
                    for role, candidate in r["options"].items()
                }
                if group == "crew"
                else {}
            )
            history.append(dict(options=options, decision=r["decision"]))
        stats = summarize(data)
        stats["shapes"] = [count(stage) for stage in stages]
        print(group, stats, picked, flush=True)
        result[group] = dict(stages=[frame(l) for l in stages], reviews=history, picked=picked, stats=stats)
    (root / "proof.svg").unlink()
    result["bank"] = list(bank)
    (out / "study.js").write_text("const study=" + json.dumps(result, ensure_ascii=False, indent=2) + ";\n")
    if out.resolve() != OUT.resolve():
        shutil.copyfile(OUT / "index.html", out / "index.html")


def live():
    def collect(group):
        if group == "crew":
            ask("director", DIRECT)
            artists()
        else:
            ask("solo", SOLO)
        reviews(group)
        return capture(group)

    crew, solo = parallel(["crew", "solo"], collect, 2)
    return dict(brief=BRIEF, target=BUDGET, crew=crew, solo=solo)


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--projects", type=Path, required=True, help="New directory for the two projects and gallery"
    )
    parser.add_argument(
        "--live", action="store_true", help="Use Codex for 38 team roles and one solo artist (49 turns)"
    )
    args = parser.parse_args()
    if args.projects.exists():
        parser.error("Choose a new directory")
    WORK = args.projects.resolve() / "answers"
    out = args.projects / "gallery"
    data = live() if args.live else json.loads((OUT / "drawings.json").read_text())
    gallery(args.projects, data, out)
    if args.live:
        (out / "drawings.json").write_text(compact(data) + "\n")
