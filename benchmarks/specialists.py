"""Run one creative director and one artist per technique on the Firefly Express brief."""

from pathlib import Path
import json
import shutil

from benchmarks import atelier, commons
from benchmarks.atelier import compact, render
from benchmarks.direction import ROOT
from tools.ensemble import parallel

OUT = ROOT / "benchmarks/runs/specialists"
SKILLS = [
    "Composition", "Visual hierarchy", "Perspective", "Proportion", "Silhouette design",
    "Negative space", "Visual rhythm", "Eye flow", "Framing",
    "Shading", "Cast shadows", "Ambient occlusion", "Highlights", "Specular reflections",
    "Rim lighting", "Bounce lighting", "Backlighting", "Subsurface scattering",
    "Volumetric lighting", "Value control",
    "Color harmony", "Color temperature", "Saturation control", "Color contrast",
    "Color grading", "Color variation", "Atmospheric perspective",
    "Texturing", "Material rendering", "Weathering", "Edge treatment", "Line weight",
    "Hatching", "Brushwork", "Detail distribution",
    "Depth layering", "Occlusion", "Atmospheric haze", "Depth of field", "Reflections",
    "Environmental effects", "Motion cues",
    "Storytelling", "Mood", "Symbolism", "Worldbuilding", "Visual surprise",
    "Stylistic consistency", "Exaggeration", "Simplification",
    "Perspective and geometry correction", "Lighting consistency", "Distraction removal",
    "Awkward intersection and tangency repair", "Thumbnail readability", "Visual complexity balance",
    "Unfinished region detection", "Challenging conventional creative decisions", "Knowing when to stop",
]
ROSTER = dict(enumerate(SKILLS, 1))


def commission(remaining, canvas, notes):
    count = min(15, len(remaining))
    return f"""{commons.BRIEF}
You are the sole creative director of {len(ROSTER)} distinct specialists. Start from scratch. You alone choose who works when and what each draws, fixes or critiques using their own technique. Everyone must take one turn. You'll see the evolving print and direct the next wave after each wave, then have a final editing turn. Think ambitiously about the composition, powerful perspective, lighting and story. Keep a coherent, distinctive print. Ensure important foundations are actually drawn. You can ask specialists to revise other artists' layers directly. They see all prior art and notes, your current wave plan and its shared guide.
Schedule exactly {count} of these unused specialists for this wave: {compact(remaining)}
Return only JSON {{"guide":"specific art direction, coordinates and layer conventions for this wave","batches":[[[id,"short concrete assignment",target_tokens],[id,"assignment",target_tokens]],...]}}. Use numeric IDs. Each batch of 1 to 3 people acts simultaneously on one snapshot. Use 3 where possible. Batches run in order. Assign 100 to 850 output tokens per person depending on need, average about 350. A shape costs about 20 tokens. Layer IDs are short slugs, z=0..999 higher paints later. Artists can add, replace or remove shapes or layers. They use five opaque primitives (polygon, rectangle, circle, ellipse, thin line). No tools, markdown or code.
Previous public notes: {compact(notes)}
Current layers: {compact(commons.ordered(canvas))}"""


def check(plan, remaining):
    ids = []
    for batch in plan["batches"]:
        if not 1 <= len(batch) <= 3:
            raise ValueError("Batch size")
        for i, job, budget in batch:
            if type(i) != int or i not in remaining or i in ids or not isinstance(job, str) or not job:
                raise ValueError(f"Bad assignment {i}")
            if type(budget) != int or not 100 <= budget <= 850:
                raise ValueError("Bad target")
            ids.append(i)
    if len(ids) != min(15, len(remaining)):
        raise ValueError("Incomplete wave")
    return ids


def instruction(job, plan, canvas, notes):
    i, task, budget = job
    who = f"specialist #{i} in {ROSTER[i]}" if i else "returning creative director, with the final edit"
    return f"""{commons.BRIEF}
You are the {who}. This is your turn. Your assignment: {task}
Creative director's current plan (batches of simultaneous [ID,task,tokens] in execution order): {compact(plan)}
Inspect the actual art when present. Make your own contribution directly with edits, including to someone else's layer when useful. Avoid trampling others in this batch. If nothing should change, give a specific observation instead. Include a public 'say' in one short sentence on your decision. Aim for {budget} tokens total, complete JSON.
{commons.RULES}
Also optional "patch":[{{"id":"existing-id","remove":[2,4],"replace":{{"3":[1,7,50,50,5]}}}}] deletes or replaces individual shapes by ONE-based index in the original layer. Don't empty it. One patch per layer. Use add for appending.
Public notes [id,note]: {compact(notes)}
Current layers: {compact(commons.ordered(canvas))}"""


def expand(snapshot, reply):
    data = reply.copy()
    puts = list(data.get("put", []))
    seen = {p["id"] for p in puts}
    for patch in data.pop("patch", []):
        key = patch["id"]
        if key in seen or key in data.get("drop", []):
            raise ValueError("Repeated layer")
        seen.add(key)
        original = snapshot[key]
        removed = set(patch.get("remove", []))
        replacements = {int(k): v for k, v in patch.get("replace", {}).items()}
        shapes = original["shapes"]
        if removed.intersection(replacements) or (removed | replacements.keys()) - set(range(1, len(shapes) + 1)):
            raise ValueError("Invalid shape number")
        puts.append(dict(original, shapes=[
            replacements.get(n, s) for n, s in enumerate(shapes, 1) if n not in removed
        ]))
    if puts:
        data["put"] = puts
    return data


def live(root, refresh=None):
    work = root / "answers"
    atelier.WORK = work
    remaining = ROSTER.copy()
    events, notes, plans = [], [], []
    canvas, sessions = {}, {}
    director = None
    batch = 0
    start = None

    def call(key, i, text):
        previous = director if i == 0 else None
        result = atelier.ask(key, text, images, previous["thread"] if previous else None)
        if sessions.setdefault(i, result["thread"]) != result["thread"]:
            raise ValueError("Wrong thread")
        usage = {k: result["usage"][k] - (previous["usage"][k] if previous else 0)
                 for k in ("input_tokens", "cached_input_tokens", "output_tokens")}
        return result, usage

    def publish():
        record = dict(brief=commons.BRIEF, skills=SKILLS, plans=plans, events=events)
        commons.save(root / "record.json", record)
        if refresh:
            refresh(record)
        return record

    images = []
    while True:
        wave = len(plans) + 1
        final_review = not remaining
        if not final_review:
            director, usage = call(f"plan{wave}", 0, commission(remaining, canvas, notes))
            start = start or director["started"]
            plan = director["response"]
            for i in check(plan, remaining):
                del remaining[i]
            elapsed = director["started"] + director["seconds"] - start
            plans.append(dict(plan=plan, usage=usage, seconds=round(elapsed, 2)))
            publish()
            batches = plan["batches"]
        else:
            batches = [[[0, "Inspect the finished print. Make any final corrections that matter, or sign off.", 550]]]
            plan = dict(guide="Final review", batches=batches)

        for jobs in batches:
            batch += 1
            base = canvas.copy()

            def draw(job):
                i = job[0]
                result, usage = call(f"skill{i:02}", i, instruction(job, plan, base, notes))
                return dict(id=i, batch=batch, turn=wave, usage=usage, error="",
                            seconds=round(result["started"] + result["seconds"] - start, 2),
                            response=expand(base, result["response"]))

            for event in sorted(parallel(jobs, draw), key=lambda e: e["seconds"]):
                try:
                    event["changed"] = commons.accept(canvas, base, event["response"])
                except ValueError as error:
                    if not str(error).startswith("Stale layer "):
                        raise
                    event["error"] = str(error)
                notes.append([event["id"], event["error"] or event["response"].get("say", "")])
                events.append(event)
            if canvas:
                proof = work / f"print-{batch}.png"
                render(commons.layers(canvas), proof)
                images = [proof]
            record = publish()
            print("Batch", batch, len(events), "turns", len(canvas), "layers", flush=True)
        if final_review:
            break
    if len(set(sessions.values())) != len(ROSTER) + 1:
        raise ValueError("Expected one distinct session per role")
    return record


class Gallery:
    """Encode each approved revision once, sharing unchanged layers across frames."""

    def __init__(self, root):
        self.root = root
        self.bank = {}
        self.frame = atelier.svg_encoder(root / "proof.svg", self.bank)
        self.frames = []
        self.canvas = {}
        self.tokens = 0

    def update(self, record, out, done):
        jobs = {i: job for p in record["plans"] for b in p["plan"]["batches"] for i, job, _ in b}
        for e in record["events"][len(self.frames):]:
            if not self.frames or self.frames[-1]["wave"] != e["turn"]:
                if e["id"]:
                    self.tokens += record["plans"][e["turn"] - 1]["usage"]["output_tokens"]
            self.tokens += e["usage"]["output_tokens"]
            changed = e.get("changed", [])
            prior = [key for key in changed if key in self.canvas]
            if changed:
                self.canvas = commons.change(self.canvas, e["response"])
            drawing = commons.layers(self.canvas)
            image = self.frames[-1]["image"] if self.frames else []
            if changed:
                image = self.frame(drawing) if drawing else []
            self.frames.append(dict(
                id=e["id"], wave=e["turn"], batch=e["batch"], seconds=e["seconds"],
                job=jobs.get(e["id"], "Review the print and decide whether to make final changes."),
                say=e["response"].get("say", ""), error=e["error"], changed=changed, revised=prior,
                image=image, shapes=atelier.count(drawing), tokens=self.tokens,
            ))
        if done:
            # Use native PNGs for all three thumbnails, including the earlier budget.
            render(commons.layers(self.canvas), out / "specialists.png")
            eligible = [
                a["batch"] for a, b in zip(self.frames, self.frames[1:])
                if a["batch"] != b["batch"] and a["tokens"] <= commons.BUDGET
            ]
            if eligible and self.tokens > commons.BUDGET:
                events = [e for e in record["events"] if e["batch"] <= eligible[-1]]
                snapshot = list(commons.replay(events))[-1]
                render(commons.layers(snapshot["canvas"]), out / "checkpoint.png")
        snap = dict(skills=record["skills"], frames=self.frames, bank=list(self.bank),
                    plans=[p["plan"] for p in record["plans"]], done=done)
        tmp = out / "timeline.tmp"
        tmp.write_text("show(" + compact(snap) + ")\n")
        tmp.replace(out / "timeline.js")


def verify(record):
    """Each specialist appears exactly once, in a batch chosen by the same director."""
    roster = dict(enumerate(record["skills"], 1))
    if roster != ROSTER or len(set(roster.values())) != len(roster):
        raise ValueError("Unexpected roster")
    schedule = []
    for wave, p in enumerate(record["plans"], 1):
        if not roster:
            raise ValueError("Extra plan")
        plan = p["plan"]
        for i in check(plan, roster):
            del roster[i]
        schedule.extend((wave, sorted(i for i, _, _ in batch)) for batch in plan["batches"])
    schedule.append((len(record["plans"]) + 1, [0]))
    frames = list(commons.replay(record["events"]))
    if roster or len(frames) != len(schedule):
        raise ValueError("Missing turns")
    for n, (frame, (wave, ids)) in enumerate(zip(frames, schedule), 1):
        if (frame["batch"] != n or frame["turn"] != wave
                or sorted(r["id"] for r in frame["reports"]) != ids):
            raise ValueError(f"Unexpected assignments in batch {n}")
    return frames


def summary(record):
    rows = record["plans"] + record["events"]
    stats = commons.totals(record["events"])
    for k in ("input_tokens", "cached_input_tokens", "output_tokens"):
        stats[k] = sum(e["usage"][k] for e in rows)
    return {k: stats[k] for k in ("turns", "seconds", "contributors", "shared", "layers", "shapes",
                                  "output_tokens", "input_tokens", "cached_input_tokens")}


def run(root, use_models):
    root.mkdir(parents=True)
    out = root / "gallery"
    out.mkdir()
    shutil.copyfile(OUT / "index.html", out / "index.html")
    comparisons = root / "commons"
    comparisons.mkdir()
    for png in ("team.png", "solo.png"):
        shutil.copyfile(commons.OUT / png, comparisons / png)
    gallery = Gallery(root)
    if use_models:
        gallery.update(dict(events=[], skills=SKILLS, plans=[]), out, False)
        print("Live gallery", (out / "index.html").as_uri(), flush=True)
        record = live(root, lambda r: gallery.update(r, out, False))
    else:
        record = json.loads((OUT / "record.json").read_text())
        commons.save(root / "record.json", record)
    verify(record)
    print(summary(record), flush=True)
    gallery.update(record, out, True)
    authors = {i: name.lower().replace(" ", "-") for i, name in ROSTER.items()}
    authors[0] = "creative-director"
    commons.project(root / "specialists.iflow", record["events"], authors)
    if not use_models and (root / "specialists.png").read_bytes() != (OUT / "specialists.png").read_bytes():
        raise ValueError("Published print differs from the replay")


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--projects", type=Path, required=True, help="New directory for the project and gallery")
    parser.add_argument("--live", action="store_true", help="Use 60 Codex sessions and 64 model turns")
    args = parser.parse_args()
    if args.projects.exists():
        parser.error("Choose a new directory")
    run(args.projects.resolve(), args.live)
