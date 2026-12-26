"""Short visual edits on the finished specialist print, with a director comparing each proof."""

import json
from pathlib import Path
import shutil

from benchmarks import atelier, commons, specialists
from benchmarks.atelier import compact, render
from benchmarks.direction import ROOT
from tools.ensemble import parallel

OUT = ROOT / "benchmarks/runs/retouch"
SOURCE = specialists.OUT / "specialists.png"
TARGET = 60
MAX_ROUNDS = 24
# Assign three independent changes per artist to keep the feedback loop short.
AREAS = [
    (0, 124, "Luminous moon, big warm sculpted smoke lighting behind the silhouette, distant alpine snow"),
    (125, 299, "Transform flat blue river into a bright reflective turquoise river, strengthen village lights, reflect them"),
    (520, 819, "Give boiler gorgeous teal cylindrical highlights, vivid brass bands, radiant headlamp bloom"),
    (300, 414, "Readable masonry arch blocks, perspective stonework and strong reflective light on piers"),
    (470, 519, "Deep red coach enamel, vintage gold livery and lively silhouettes in coach windows"),
    (820, 999, "Enchanting luminous foreground fireflies, deeper rich trees, textured river banks"),
    (415, 469, "Make smoke billows glow amber coral from below, rhythm of steam, believable rail sleepers"),
    (125, 299, "Refine the little village with recognizable illuminated cottages and the ambient light on the bank"),
    (520, 819, "Polished metal wheel and linkage detail, cowcatcher, engineer's cab detailing"),
    (0, 124, "Refine faceted mountain ridgelines, glowing horizon and high contrast star accents"),
    (300, 414, "Bridge keystone relief, masonry shadows, dark coping and warm highlights on edges"),
    (125, 299, "Give receding hills overlapping pine silhouettes, river shadow shapes, reflected sky"),
    (520, 819, "Bold firefly emblem for the locomotive, brass pipes and fittings, strengthen the engine's contour"),
    (820, 999, "Distinct near foliage, branches, glowing wings. Preserve darkness and negative space"),
    (470, 519, "Carriage roof and steps, coupling mechanics, ornate inset panel motifs"),
    (125, 299, "Dramatic luminous lamp beam, realistic light falloff, valley atmospheric depth"),
    (415, 469, "Refine steam volume and color, clean up silhouette joins, motion at the stack"),
    (300, 414, "Improve weak parts of bridge, make its arches sing and convey depth without clutter"),
    (0, 124, "Improve quiet sky, sunset and mountain contours. Correct rather than clutter"),
    (520, 819, "Fix locomotive geometry issues, negative spaces, final specular polish"),
    (125, 299, "Fix awkward river edges and improve the sense of distance behind the arches"),
    (470, 519, "Refine rhythm, detail and light in the carriages, adjust distracting marks"),
    (820, 999, "Improve the foreground with subtle organic accents, edit distracting spots and shapes"),
    (415, 469, "Tidy any clutter, refine silhouette of steam, add intentional detail along track"),
]


def initial():
    record = json.loads((specialists.OUT / "record.json").read_text())
    return specialists.verify(record)[-1]["canvas"]


def propose(key, area, canvas, image):
    low, high, focus = area
    local = [l for l in commons.ordered(canvas) if low <= l["z"] <= high]
    prompt = f"""{commons.BRIEF}
Inspect the attached current print. As a specialist, make THREE independent quick edits. Focus: {focus}. Aim at conspicuous artistic improvements. Each change must stand alone on the original snapshot, be beautiful and visible at poster scale. Look for flat areas needing richness or polish. Preserve clear forms. No labels, borders or numbers. Prefer directly improving existing shapes.
Return only a JSON array of THREE objects. Each object: {{"say":"short concrete edit description","add":[{{"id":"existing-id","shapes":[...]}}]}}. Optional alternative "patch":[{{"id":"existing-id","replace":{{"2":[...]}},"remove":[4]}}] to change shapes by ONE-based number. Don't empty a layer. Or "put":[{{"id":"new-unique-slug","z":{low},"shapes":[...]}}] for NEW layers at integer z={low}..{high} only, higher paints later. Each proposal may affect different shapes on the same layer. Use about 5 to 9 purposeful shapes per edit, aim under 520 tokens total. Each goes to a director for individual visual review.
{commons.FORMAT}
Layers you may edit: {compact(local)}"""
    return atelier.ask(key, prompt, [image])


def edit(canvas, proposal):
    data = specialists.expand(canvas, proposal)
    # A patch may replace a single shape with a group of adjacent shapes.
    if "put" in data:
        data["put"] = [
            dict(item, shapes=[shape for v in item["shapes"]
                               for shape in (v if isinstance(v[0], list) else [v])])
            for item in data["put"]
        ]
    return commons.change(canvas, data)


def review(index, rows, files, prior):
    prompt = f"""You are the creative director for a second pass on The Firefly Express, a vintage print. First image is the current print. Each following image is ONE independent candidate against the SAME first image, in listed order. Inspect each compared to the first. Accept beneficial improvements in depth, craftsmanship, lighting, color, story or detail, including small ones. Reject clutter, visible defects, inaccurate geometry, redundant edits or changes that weaken the scene. Check compatibility among your picks. Don't assume the proposal achieved what it claims. No quota.
Candidates: {compact([[r["id"], r["proposal"]["say"]] for r in rows])}
Return only JSON {{"accept":[ids of winners as integers],"reject":{{"id":"few words on why"}}}}. Use actual IDs. No tools or markdown."""
    return atelier.ask(f"review{index:02}", prompt, files, prior["thread"] if prior else None)


def proofs(root, index, canvas, before):
    def artist(n):
        area = AREAS[n % len(AREAS)]
        return propose(f"artist{n:02}", area, canvas, before)

    answers = parallel(range(index * 3, index * 3 + 3), artist)
    rows = []
    for a, answer in enumerate(answers):
        if len(answer["response"]) != 3:
            raise ValueError("Expected three edits")
        for p in answer["response"]:
            rows.append(dict(id=index * 9 + len(rows) + 1, proposal=p, artist=index * 3 + a))

    def proof(row):
        path = root / f'candidate-{row["id"]}.png'
        try:
            render(commons.layers(edit(canvas, row["proposal"])), path)
        except (KeyError, ValueError, TypeError, IndexError) as exc:
            row["reason"] = "Invalid drawing: " + str(exc)[:80]
            return None
        return path

    files = parallel(rows, proof)
    return rows, answers, [before] + [f for f in files if f]


def live(root, refresh=None):
    atelier.WORK = root / "answers"
    canvas = initial()
    before = SOURCE
    prior = None
    accepted = 0
    rounds = []
    while accepted < TARGET:
        index = len(rounds)
        if index >= MAX_ROUNDS:
            raise RuntimeError(f"Stopped after {MAX_ROUNDS} rounds with {accepted} approved edits")
        base = canvas
        rows, answers, files = proofs(root, index, canvas, before)
        ready = [r for r in rows if "reason" not in r]
        director = review(index, ready, files, prior)
        if prior and director["thread"] != prior["thread"]:
            raise ValueError("Director changed")
        decision = director["response"]
        for row in ready:
            i = row["id"]
            proposal = row["proposal"]
            if i not in decision["accept"]:
                row["reason"] = decision["reject"].get(str(i), "Declined")
                continue
            if accepted == TARGET:
                row["reason"] = "Target reached"
                continue
            if any(base.get(p["id"]) != canvas.get(p["id"]) for op in ("patch", "put")
                   for p in proposal.get(op, [])):
                row["reason"] = "Conflicting edit"
                continue
            revised = edit(canvas, proposal)
            path = root / f"edit-{accepted + 1}.png"
            render(commons.layers(revised), path)
            if path.read_bytes() == before.read_bytes():
                row["reason"] = "No visible change"
                continue
            accepted += 1
            row["number"] = accepted
            canvas, before = revised, path
        usage = {k: director["usage"][k] - (prior["usage"][k] if prior else 0)
                 + sum(a["usage"][k] for a in answers)
                 for k in ("input_tokens", "output_tokens", "cached_input_tokens")}
        rounds.append(dict(rows=rows, usage=usage))
        prior = director
        commons.save(root / "record.json", rounds)
        if refresh:
            refresh(rounds)
        print("Round", index, "accepted", accepted, flush=True)
    return rounds


class Gallery:
    def __init__(self, root):
        self.canvas = initial()
        self.bank = {}
        self.layer_cache = {}
        self.root = root
        self.base = self.frame(self.canvas)
        self.frames = []
        self.count = 0
        self.index = 0

    def frame(self, canvas):
        from xml.etree import ElementTree as xml

        layers = commons.layers(canvas)
        keys = [compact(layer) for layer in layers]
        missing = [(k, layer) for k, layer in zip(keys, layers) if k not in self.layer_cache]
        if missing:
            xml.register_namespace("", "http://www.w3.org/2000/svg")
            path = self.root / "layers.svg"
            render([layer for k, layer in missing], path)
            groups = xml.parse(path).getroot()
            if len(groups) != len(missing):
                raise ValueError("Invalid SVG layer count")
            for (k, _), group in zip(missing, groups):
                group.attrib.pop("id", None)
                group.attrib.pop("data-id", None)
                text = xml.tostring(group, encoding="unicode")
                self.layer_cache[k] = self.bank.setdefault(text, len(self.bank))
        return [self.layer_cache[k] for k in keys]

    def update(self, rounds, out):
        for rnd in rounds[self.index:]:
            base = self.canvas
            for row in rnd["rows"]:
                p = row["proposal"]
                kept = "number" in row
                before = self.canvas if kept else base
                after = before if row.get("reason", "").startswith("Invalid drawing:") else edit(before, p)
                if kept:
                    self.canvas = after
                    self.count += 1
                    if self.count != row["number"]:
                        raise ValueError("Out-of-order edit")
                self.frames.append(dict(id=row["id"], number=row.get("number"), say=p["say"],
                                        reason=row.get("reason", ""), before=self.frame(before),
                                        after=self.frame(after)))
            self.index += 1
        done = self.count == TARGET
        render(commons.layers(self.canvas), out / "retouched.png")
        data = dict(base=self.base, frames=self.frames, bank=list(self.bank), done=done)
        temp = out / "timeline.tmp"
        temp.write_text("show(" + compact(data) + ")\n")
        temp.replace(out / "timeline.js")


def revisions(rows):
    """Import the original as one revision. Each retained edit gets its own undo step."""
    canvas = initial()
    yield dict(id=-1, changed=list(canvas), response={"put": commons.ordered(canvas)})
    n = 0
    for row in rows:
        if "number" not in row:
            continue
        n += 1
        if row["number"] != n or "reason" in row:
            raise ValueError("Inconsistent decision")
        updated = edit(canvas, row["proposal"])
        changed = sorted(k for k in updated if canvas.get(k) != updated[k])
        if not changed or canvas.keys() - updated.keys():
            raise ValueError("Expected a visible edit without deleted layers")
        yield dict(id=row["artist"], changed=changed,
                   response={"put": [updated[k] for k in changed]})
        canvas = updated
    if n != TARGET:
        raise ValueError(f"Expected {TARGET} edits, got {n}")


def project(root, rows):
    authors = {i: f"artist{i:02}" for i in range(MAX_ROUNDS * 3)}
    authors[-1] = "specialists"
    return commons.project(root / "retouched.iflow", revisions(rows), authors)


def run(root, use_models):
    root.mkdir(parents=True)
    out = root / "gallery"
    out.mkdir()
    shutil.copyfile(OUT / "index.html", out / "index.html")
    for source in (SOURCE, commons.OUT / "solo.png"):
        folder = root / source.parent.name
        folder.mkdir()
        shutil.copyfile(source, folder / source.name)
    gallery = Gallery(root)
    if use_models:
        print("Live gallery", (out / "index.html").as_uri(), flush=True)
        rounds = live(root, lambda d: gallery.update(d, out))
    else:
        rounds = json.loads((OUT / "record.json").read_text())
        gallery.update(rounds, out)
    project(root, (row for rnd in rounds for row in rnd["rows"]))
    if not use_models and (root / "retouched.png").read_bytes() != (OUT / "retouched.png").read_bytes():
        raise ValueError("Published print differs from replay")


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--projects", type=Path, required=True, help="New directory for the project and gallery")
    parser.add_argument("--live", action="store_true", help="Request new edits using the Codex CLI")
    args = parser.parse_args()
    run(args.projects.resolve(), args.live)
