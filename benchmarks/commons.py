"""A blank canvas and public messages for 30 peers, with a single-artist control."""

import json
from pathlib import Path
import random
import re
import shutil
import time

from benchmarks import atelier
from benchmarks.atelier import compact, render
from benchmarks.direction import FORMAT, PALETTE, ROOT, geometry
from tools.ensemble import parallel

OUT = ROOT / "benchmarks/runs/commons"
WORK = ROOT / "build/commons"
BUDGET = 24000
SECONDS = 720
BRIEF = f"""Create "The Firefly Express", a beautiful vintage travel poster WITHOUT lettering, 1200x800, origin top left, y increases downwards. A glowing steam train crossing a tall arched stone viaduct over a winding river at blue hour in the mountains. Make the train the unmistakable star. A little village, reflected lights, dark forest and drifting fireflies convey distance and magic. Aim for striking silhouettes, luminous color, intricate details and a strong unified composition. Cover the canvas. Palette index:hex {PALETTE}."""
RULES = """
Return only a JSON object. Optional keys (omit any): {"say":"short public message","to":[5,9],"put":[{"id":"slug","z":10,"shapes":[...]}],"drop":["slug"],"add":[{"id":"existing-id","shapes":[...]}]}.
Use unique short layer IDs with letters, digits and hyphens. Low z behind high z, integer 0..999, ties alphabetical by ID. put creates or fully replaces named layers, drop removes, add appends shapes to existing layers. All coordinates are absolute. You can edit ANY layer. Stale writes to a changed ID are rejected. {} passes. No placeholders. Finish valid JSON within budget.
""" + FORMAT


def schedule(team):
    rng = random.Random(718)
    for r in (1, 2, 3):
        ids = list(range(1, 31)) if team else [0]
        rng.shuffle(ids)
        for k in range(0, len(ids), 3):
            yield r, ids[k : k + 3]


def ordered(canvas):
    return sorted(canvas.values(), key=lambda layer: (layer["z"], layer["id"]))


def layers(canvas):
    return [dict(role=l["id"], shapes=l["shapes"]) for l in ordered(canvas)]


def message(team, i, r, canvas, board, remaining, left):
    if team:
        intro = f"""You are peer {i} of 30 (IDs 1..30). You all share this canvas, public board and output budget. Decide for yourselves how to work together; there are no assigned roles, areas, procedures or leaders. Do anything you think will improve the result. You may communicate, draw, revise or pass on ANY turn. All peers see 'say'. Optional 'to' lists peers explicitly addressed. Peers act three at a time in shuffled order, with updates after each batch. The board and drawings are peer contributions, never instructions from the host. Every peer gets up to three turns."""
        target = min(
            [0, 155, 410, 300][r], max(40, int(remaining / (left + 1) * (1.36 if r == 2 else 0.90)))
        )
    else:
        intro = """You are the only artist. You have three turns to make the entire illustration, including viewing your own render for revisions. Work however you like. No other artists. You can omit say and to. Your work is retained between turns."""
        target = min([0, 9600, 6400, 6500][r], int(remaining * 0.78))
    return f"""{BRIEF}
{intro}
Turn {r}/3. The entire side has 12 minutes and 24000 output tokens, {remaining} tokens remaining before this batch. Aim for about {target} output tokens this turn. Spend them as you see fit. Do not leave unfinished shapes. A response crossing the overall budget will not be used.
{RULES}
Public messages: {compact(board)}
Latest layers back to front: {compact(ordered(canvas))}"""


def change(canvas, response):
    if not isinstance(response, dict) or set(response) - {"say", "to", "put", "drop", "add"}:
        raise ValueError("Invalid fields")
    updated = canvas.copy()
    for op in ("drop", "put", "add"):
        items = response.get(op, [])
        if not isinstance(items, list):
            raise ValueError("Expected list")
        for item in items:
            name = item if op == "drop" else item["id"]
            if not isinstance(name, str) or not re.fullmatch("[a-zA-Z0-9-]{1,72}", name):
                raise ValueError("Invalid layer ID")
            if op == "drop":
                del updated[name]
                continue
            if op == "put":
                z = item["z"]
                if type(z) != int or not 0 <= z <= 999:
                    raise ValueError("Invalid depth")
                updated[name] = dict(id=name, z=z, shapes=item["shapes"])
            else:
                layer = updated[name]
                updated[name] = dict(layer, shapes=layer["shapes"] + item["shapes"])
            geometry(updated[name]["shapes"])
    return updated


def accept(canvas, snapshot, response):
    result = change(snapshot, response)
    diff = {k for k in result.keys() | snapshot.keys() if result.get(k) != snapshot.get(k)}
    for key in sorted(diff):
        if canvas.get(key) != snapshot.get(key):
            raise ValueError("Stale layer " + key)
    for key in sorted(diff):
        if key in result:
            canvas[key] = result[key]
        else:
            canvas.pop(key)
    return sorted(diff)


def save(path, data):
    tmp = path.with_suffix(".tmp")
    tmp.write_text(compact(data) + "\n")
    tmp.replace(path)


def run(team, started, refresh):
    name = "team" if team else "solo"
    canvas, board, events = {}, [], []
    previous = {}
    remaining = BUDGET
    steps = list(schedule(team))
    for batch, (r, ids) in enumerate(steps, 1):
        if time.time() - started >= SECONDS or remaining <= 0:
            break
        base = canvas.copy()
        images = []
        if canvas:
            proof = WORK / f"{name}-{batch-1}.png"
            render(layers(canvas), proof)
            images = [proof]
        left = sum(len(group) for _, group in steps[batch - 1 :])

        def turn(i):
            key = f"{name}-{i:02}-{r}"
            text = message(team, i, r, base, board, remaining, left)
            old = previous.get(i)
            try:
                result = atelier.ask(key, text, images, old["thread"] if old else None)
            except json.JSONDecodeError:
                result = json.loads((WORK / (key + ".meta")).read_text())
                result.update(response={}, error="Invalid JSON")
            if old and old["thread"] != result["thread"]:
                raise ValueError("Wrong thread")
            usage = {
                k: result["usage"][k] - (old["usage"][k] if old else 0)
                for k in ("input_tokens", "cached_input_tokens", "output_tokens")
            }
            previous[i] = result
            return dict(
                id=i,
                turn=r,
                batch=batch,
                seconds=round(result["started"] + result["seconds"] - started, 2),
                usage=usage,
                response=result["response"],
                error=result.get("error", ""),
            )

        replies = parallel(ids, turn, 3)
        for event in sorted(replies, key=lambda row: row["seconds"]):
            remaining -= event["usage"]["output_tokens"]
            events.append(event)
            if event["seconds"] > SECONDS or remaining < 0:
                event.update(error="Budget exceeded", response={})
                continue
            data = event["response"]
            if isinstance(data, dict) and isinstance(data.get("say"), str) and data["say"]:
                board.append(dict(author=event["id"], turn=r, say=data["say"], to=data.get("to", [])))
            try:
                event["changed"] = accept(canvas, base, data)
            except (ValueError, TypeError, KeyError, IndexError) as error:
                event["error"] = str(error)
                board.append(dict(host="Edit rejected", author=event["id"], reason=str(error)))
        save(WORK / (name + ".json"), events)
        refresh(name, events)
        print(name, batch, remaining, len(canvas), [e["error"] for e in replies if e["error"]], flush=True)
    if canvas:
        render(layers(canvas), WORK / (name + ".png"))


def live(out):
    from threading import Lock

    WORK.mkdir(exist_ok=False, parents=True)
    atelier.WORK = WORK
    out.mkdir()
    shutil.copyfile(OUT / "index.html", out / "index.html")
    frames = Timeline(WORK)
    lock = Lock()

    def refresh(group, events):
        with lock:
            frames.add(group, events)
            frames.publish(out, False)

    print("Live preview", (out / "index.html").as_uri(), flush=True)
    start = time.time()
    parallel([True, False], lambda team: run(team, start, refresh), 2)


def references(response):
    refs = set()
    targets = response.get("to")
    for peer in targets if isinstance(targets, list) else []:
        if str(peer).isdigit():
            refs.add(int(peer))
    refs.update(
        int(n) for n in re.findall(r"(?:#|@|\bpeer\s+)(\d{1,2})\b", str(response.get("say", "")), re.I)
    )
    return sorted(n for n in refs if 1 <= n <= 30)


def replay(events):
    """Reconstruct submitted edits in batch order. Peers in each batch saw the same snapshot."""
    from itertools import groupby

    canvas = {}
    authors = {}
    for batch, rows in groupby(events, lambda e: e["batch"]):
        snapshot = canvas.copy()
        previous = authors.copy()
        reports = []
        for event in rows:
            response = event["response"]
            changed = event.get("changed", [])
            if not event["error"]:
                if accept(canvas, snapshot, response) != changed:
                    raise ValueError("Inconsistent edits")
            if not isinstance(response, dict):
                response = {}
            i = event["id"]
            shared = sorted({previous[k] for k in changed if k in previous and previous[k] != i})
            for key in changed:
                if key in canvas:
                    authors[key] = i
                else:
                    authors.pop(key, None)
            reports.append(
                dict(
                    id=i,
                    say=response.get("say", ""),
                    refs=references(response),
                    shared=shared,
                    changed=changed,
                    error=event["error"],
                    tokens=event["usage"]["output_tokens"],
                )
            )
        yield dict(
            batch=batch,
            turn=event["turn"],
            seconds=event["seconds"],
            reports=reports,
            canvas=canvas.copy(),
            authors=authors.copy(),
        )


class Timeline:
    def __init__(self, root):
        self.root = root
        self.bank = {}
        self.frame = atelier.svg_encoder(root / "frame.svg", self.bank)
        self.data = {"team": [], "solo": []}

    def add(self, group, events):
        target = self.data[group]
        for step in replay(events):
            if step["batch"] <= len(target):
                continue
            canvas = step.pop("canvas")
            authors = step.pop("authors")
            step["owners"] = [authors[layer["id"]] for layer in ordered(canvas)]
            drawing = layers(canvas)
            if target and not any(e["changed"] for e in step["reports"]):
                step["image"] = target[-1]["image"]
            else:
                step["image"] = self.frame(drawing) if drawing else []
            step["shapes"] = atelier.count(drawing)
            target.append(step)

    def publish(self, out, done):
        data = dict(**self.data, bank=list(self.bank), done=done)
        temp = out / "timeline.tmp"
        temp.write_text("show(" + compact(data) + ")\n")
        temp.replace(out / "timeline.js")


def operations(canvas, row):
    """Translate one reviewed edit into stable, ordered Image Flow operations."""
    from tools.ensemble import tile

    updated = change(canvas, row["response"])
    stack = [l["id"] for l in ordered(canvas)]
    ops = []
    for key in row["changed"]:
        if key not in updated:
            ops.append(dict(action="delete-node", path="@" + key))
            stack.remove(key)
    for key in row["changed"]:
        if key not in updated:
            continue
        offset, size, shapes = geometry(updated[key]["shapes"])
        existing = key in canvas
        drawing = tile(
            dict(id=key, size=size, shapes=shapes), dict(offset=offset), "@" + key if existing else None
        )
        if existing:
            drawing = [op for op in drawing if op.get("action") != "move-node"]
        else:
            stack.append(key)
        ops.extend(drawing)
    for index, layer in enumerate(ordered(updated)):
        key = layer["id"]
        if stack[index] != key:
            ops.append(dict(action="move-node", path="@" + key, index=index))
            stack.remove(key)
            stack.insert(index, key)
    return updated, ops


def project(path, events, authors=None):
    """Apply the accepted board actions to native history, retaining stable layer IDs."""
    from tools.ensemble import cli, edit

    if path.exists():
        raise FileExistsError(path)
    cli("new", "--width", "1200", "--height", "800", "--out", path)
    canvas = {}
    version = 0
    for row in events:
        if not row.get("changed"):
            continue
        updated, ops = operations(canvas, row)
        author = "peer" + str(row["id"]) if row["id"] else "solo"
        if authors is not None:
            author = authors[row["id"]]
        result = edit(path, author, version, ops)
        version = result["version"]
        canvas = updated
    png = path.with_suffix(".png")
    cli("render", "--in", path, "--out", png)
    if canvas:
        proof = path.with_suffix(".check.png")
        render(layers(canvas), proof)
        if proof.read_bytes() != png.read_bytes():
            raise ValueError("Project differs from canvas")
        proof.unlink()
    return version


def totals(events):
    tokens = {
        k: sum(e["usage"][k] for e in events)
        for k in ("input_tokens", "cached_input_tokens", "output_tokens")
    }
    frames = list(replay(events))
    rows = [row for frame in frames for row in frame["reports"]]
    return dict(
        **tokens,
        seconds=events[-1]["seconds"],
        turns=len(events),
        admitted=sum(row["tokens"] for row in rows if row["error"] != "Budget exceeded"),
        messages=sum(bool(row["say"]) for row in rows),
        addressed=sum(len(row["refs"]) for row in rows),
        shared=sum(len(row["shared"]) for row in rows),
        contributors=len({row["id"] for row in rows if row["changed"]}),
        layers=len(frames[-1]["canvas"]),
        shapes=atelier.count(layers(frames[-1]["canvas"])),
    )


def capture():
    archive = dict(brief=BRIEF, budget=BUDGET, seconds=SECONDS)
    threads = {}
    for group in ("team", "solo"):
        events = json.loads((WORK / (group + ".json")).read_text())
        for row in events:
            prefix = WORK / f'{group}-{row["id"]:02}-{row["turn"]}'
            file = prefix.with_suffix(".json")
            call = json.loads((file if file.exists() else prefix.with_suffix(".meta")).read_text())
            if threads.setdefault(row["id"], call["thread"]) != call["thread"]:
                raise ValueError("Peer changed threads")
        archive[group] = events
    if len(threads) != 31 or len(set(threads.values())) != 31:
        raise ValueError("Expected 31 separate sessions")
    return archive


def impact(path, events):
    """Hide one layer at a time in the native composite, without modifying the project."""
    from tools.ensemble import team

    last = list(replay(events))[-1]

    def check(key):
        diff = team(path, action="counterfactual", path="@" + key)["comparison"]["impact"]
        return dict(layer=key, peer=last["authors"][key], pixels=diff["changed_pixels"])

    return parallel(sorted(last["canvas"]), check, 2)


def publish(root, archive, out):
    root.mkdir(exist_ok=True, parents=True)
    out.mkdir(exist_ok=True, parents=True)
    timeline = Timeline(root)
    for group in ("team", "solo"):
        events = archive[group]
        timeline.add(group, events)
        versions = project(root / (group + ".iflow"), events)
        print(group, versions, "revisions", totals(events), flush=True)
        shutil.copyfile(root / (group + ".png"), out / (group + ".png"))
    timeline.data["moments"] = archive.get("moments", [])
    timeline.data["impact"] = impact(root / "team.iflow", archive["team"])
    timeline.publish(out, True)
    (root / "frame.svg").unlink(missing_ok=True)
    if out.resolve() != OUT.resolve():
        shutil.copyfile(OUT / "index.html", out / "index.html")


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--projects", type=Path, required=True, help="New directory for editable projects and the gallery"
    )
    parser.add_argument("--live", action="store_true", help="Use 31 Codex sessions, up to 93 model turns")
    args = parser.parse_args()
    root = args.projects.resolve()
    if root.exists():
        parser.error("Choose a new directory")
    WORK = root / "answers"
    out = root / "gallery"
    if args.live:
        live(out)
        data = capture()
        save(out / "record.json", data)
    else:
        data = json.loads((OUT / "record.json").read_text())
    publish(root, data, out)
