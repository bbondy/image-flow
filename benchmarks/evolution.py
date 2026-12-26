"""Independent changes to a finished print, judged from rendered alternatives."""

import json
from pathlib import Path

from benchmarks import atelier
from benchmarks.atelier import EDIT_FORMAT, description, render, compact
from benchmarks.direction import ROOT, BRIEF
from benchmarks.patches import apply
from tools.ensemble import parallel

WORK = ROOT / "build/evolution"
OUT = ROOT / "benchmarks/runs/evolution"
SOURCE = atelier.OUT / "solo.png"
N = 30
LIMIT = 835


def original():
    archive = json.loads((atelier.OUT / "drawings.json").read_text())
    stages, _, decision = atelier.playback(archive["solo"], "solo")
    return stages[decision["pick"]]


def message(i, layers):
    return f"""{BRIEF}
Independent entry {i:02}. This is a finished print. Study the supplied image and choose your OWN best idea to improve it. You have no assigned role, region or task. Look for a change worth keeping at normal viewing size. Preserve what works. You may simplify, replace, move or add. Choose one coherent idea, anywhere on the canvas. It can affect several layers. Up to 20 new shapes. Aim below 650 output tokens. Your proposal competes with the untouched original. Only submit changes you genuinely prefer.
{EDIT_FORMAT}
Current drawing, back to front: {description(layers)}"""


def collect():
    atelier.WORK = WORK
    WORK.mkdir(exist_ok=True, parents=True)
    layers = original()
    proof = WORK / "original.png"
    render(layers, proof)
    if proof.read_bytes() != SOURCE.read_bytes():
        raise ValueError("Source print differs from the archived drawing")

    def draw(i):
        key = f"artist{i:02}"
        response = atelier.ask(key, message(i, layers), [proof])["response"]
        edited = apply(layers, [response], limit=LIMIT)
        render(edited, WORK / f"{key}.png")

    parallel(range(1, N + 1), draw, 3)


def batch_ids(b):
    return list(range(b * 6 + 1, b * 6 + 7))


def paths(ids):
    return [WORK / "original.png"] + [WORK / f"artist{i:02}.png" for i in ids]


def ballot(ids):
    return f"""{BRIEF}
You are the only curator. Evaluate only this batch of real renders. The FIRST image is the unchanged original. Subsequent images are independent alternatives in this exact order: {ids}. Compare them at the size of the whole print. Pay attention to silhouettes, attachment points and clarity. Shortlist at most two entries that make a genuine improvement. For multiple variations of the same concept, keep only the strongest execution. Leave the shortlist empty if the original is best. Identify entries only by the given integer IDs. Give a brief visual reason for each of the six, including deficiencies if any. No tools. Return only JSON {{"keep":[1],"notes":{{"1":"short reason for this specific render"}}}} with notes for every supplied entry ID."""


def validate(ids, chosen, maximum):
    if (
        not isinstance(chosen, list)
        or len(chosen) > maximum
        or any(type(i) != int or i not in ids for i in chosen)
        or len(set(chosen)) != len(chosen)
    ):
        raise ValueError(f"Invalid selection {chosen} from {ids}")
    return chosen


def advance(ids, reply):
    if set(reply["notes"]) != {str(i) for i in ids}:
        raise ValueError("Missing curator notes")
    return validate(ids, reply["keep"], 2)


def screen(b):
    atelier.WORK = WORK
    ids = batch_ids(b)
    thread = atelier.load("heat0")["thread"] if b else None
    result = atelier.ask(f"heat{b}", ballot(ids), paths(ids), thread)
    return advance(ids, result["response"])


def shortlist():
    return [i for b in range(N // 6) for i in screen(b)]


def match(ids):
    return f"""{BRIEF}
You are now comparing the shortlisted images side by side. The FIRST image is the original, then the finalists in this exact order: {ids}. Choose the strongest compatible set to test together, up to four. Avoid doubling up on a concept or location. Prefer the original over a marginal change. Explain the choice for each finalist very briefly. Return only JSON {{"try":[1],"notes":{{"1":"reason"}}}}. Use only the supplied IDs and include notes for all finalists. No tools."""


def variants(chosen):
    """Keep the original, isolated finalists and each leave-one-out version eligible."""
    groups = [[], chosen] + [[n] for n in chosen] + [[m for m in chosen if m != n] for n in chosen]
    return [g for i, g in enumerate(groups) if g not in groups[:i]]


def decide(size):
    return f"""{BRIEF}
Pick the best actual complete print. The attached {size} prints are numbered from 1 in the order shown. One is the original. Treat them equally, including the option of leaving the artwork alone. Look critically at negative space and tiny unintended interactions. Prefer a restrained composition if quality is tied. Choose by image position, NOT by earlier artist ID. Return only JSON {{"position":1,"why":"one short sentence describing exactly what works better than the alternatives"}}. No tools."""


def competition():
    atelier.WORK = WORK
    ids = shortlist()
    if not ids:
        return
    thread = atelier.load("heat0")["thread"]
    reply = atelier.ask("finalists", match(ids), paths(ids), thread)["response"]
    chosen = validate(ids, reply["try"], 4)
    if not chosen:
        return
    base = original()
    alternatives = []
    for i, group in enumerate(variants(chosen)):
        image = WORK / f"option{i}.png"
        render(apply(base, [atelier.load(f"artist{n:02}")["response"] for n in group], limit=LIMIT), image)
        alternatives.append(image)
    atelier.ask("selection", decide(len(alternatives)), alternatives, thread)


def capture():
    artists = [f"artist{i:02}" for i in range(1, N + 1)]
    judges = [f"heat{i}" for i in range(N // 6)]
    judges.extend(k for k in ("finalists", "selection") if (WORK / f"{k}.json").exists())
    calls = {k: atelier.load(k) for k in artists + judges}
    if len({calls[k]["thread"] for k in artists}) != N or len({calls[k]["thread"] for k in judges}) != 1:
        raise ValueError("Expected separate artists and one returning curator")
    start = min(c["started"] for c in calls.values())
    finish = max(c["started"] + c["seconds"] for c in calls.values())
    # Resumed curator turns report cumulative usage.
    usage = {
        k: sum(calls[n]["usage"][k] for n in artists + [judges[-1]])
        for k in ("input_tokens", "cached_input_tokens", "output_tokens")
    }
    return dict(
        seconds=round(finish - start, 2),
        usage=usage,
        proposals=[calls[k]["response"] for k in artists],
        decisions={k: calls[k]["response"] for k in judges},
    )


def playback(record):
    proposals = record["proposals"]
    if len(proposals) != N:
        raise ValueError("Expected 30 proposals")
    decisions = record["decisions"]
    ids = [i for b in range(N // 6) for i in advance(batch_ids(b), decisions[f"heat{b}"])]
    chosen = validate(ids, decisions["finalists"]["try"], 4) if ids else []
    groups = variants(chosen)
    position = decisions["selection"]["position"] if chosen else 1
    if type(position) != int or not 1 <= position <= len(groups):
        raise ValueError("Invalid print number")
    selected = groups[position - 1]
    base = original()

    def combine(group):
        return apply(base, [proposals[i - 1] for i in group], limit=LIMIT)

    return base, ids, chosen, selected, combine(selected)


def gallery(root, record, out):
    import shutil

    root.mkdir(parents=True, exist_ok=True)
    out.mkdir(parents=True, exist_ok=True)
    base, ids, chosen, selected, result = playback(record)
    stages = [base]
    for i in selected:
        stages.append(
            apply(base, [record["proposals"][j - 1] for j in selected[: len(stages)]], limit=LIMIT)
        )
    atelier.project(root, "evolved", stages, len(selected), authors=[f"artist{i:02}" for i in selected])
    shutil.copyfile(root / "evolved.png", out / "evolved.png")
    bank = {}
    frame = atelier.svg_encoder(root / "proof.svg", bank)
    view = dict(
        original=frame(base),
        final=frame(result),
        shortlist=ids,
        chosen=chosen,
        selected=selected,
        before=atelier.count(base),
        after=atelier.count(result),
        entries=[],
    )
    decisions = record["decisions"]
    view["why"] = decisions.get("selection", {}).get("why", "The curator retained the original.")
    for i, p in enumerate(record["proposals"], 1):
        edited = apply(base, [p], limit=LIMIT)
        batch = decisions[f"heat{(i-1)//6}"]
        note = decisions.get("finalists", {}).get("notes", {}).get(str(i), batch["notes"][str(i)])
        view["entries"].append(
            dict(
                frame=frame(edited),
                box=atelier.focus(base, edited),
                why=p["why"],
                note=note,
                delta=atelier.count(edited) - atelier.count(base),
            )
        )
    view["bank"] = list(bank)
    (root / "proof.svg").unlink()
    (out / "study.js").write_text("const study=" + json.dumps(view, ensure_ascii=False, indent=2) + ";\n")
    if out.resolve() != OUT.resolve():
        shutil.copyfile(OUT / "index.html", out / "index.html")
    print("Shortlisted", ids, "Tried", chosen, "Selected", selected, view["why"])


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--projects", type=Path, required=True, help="New directory for the layered print and gallery"
    )
    parser.add_argument(
        "--live", action="store_true", help="Run 30 Codex artists and one curator with up to seven ballots"
    )
    args = parser.parse_args()
    if args.projects.exists():
        parser.error("Choose a new directory")
    WORK = args.projects.resolve() / "answers"
    out = args.projects / "gallery"
    if args.live:
        collect()
        competition()
        record = capture()
        out.mkdir(exist_ok=True)
        (out / "record.json").write_text(compact(record) + "\n")
    else:
        record = json.loads((OUT / "record.json").read_text())
    gallery(args.projects, record, out)
