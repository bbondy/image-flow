"""Explore competing whole-print edits on isolated forks, then select and refine one."""

import argparse
import json
from pathlib import Path
from concurrent.futures import ThreadPoolExecutor
import time

from benchmarks import atelier, commons, scale
from benchmarks.atelier import compact, render

DIRECTIONS = {
    2: "Explore bold graphic economy, large confident silhouettes and a daring use of open space.",
    3: "Explore a surprising, dynamic composition with strong movement and asymmetry.",
    4: "Explore naturalistic detail, delicate edges, reflected light and spatial depth.",
}


def run(root):
    out = root / "explore"
    out.mkdir()
    atelier.WORK = root / "answers"
    first = json.loads((root / "1" / "events.json").read_text())[0]
    if not first.get("changed"):
        raise ValueError("The common draft must exist")
    first["call"] = "session-1-1-1"
    start = time.monotonic() - first["seconds"]
    deadline = start + scale.SECONDS
    brief = scale.load_brief(root)
    events = [first]
    previous = {}
    base = commons.change({}, first["response"])
    remaining = scale.OUTPUT - first["usage"]["output_tokens"]
    total = scale.TOTAL - sum(first["usage"][k] for k in ("input_tokens", "output_tokens"))
    draft = out / "opening.png"
    render(commons.layers(base), draft)

    def call(i, batch, task, images, target):
        turn = 2 if batch == 4 else 1
        key = f"explore-{i}-{turn}"
        prompt = f"""{brief}
The project has {scale.SECONDS} seconds and {scale.OUTPUT} output tokens including all branches. {remaining} output tokens remain before this batch. Aim for {target} tokens for your reply including JSON. No tools. {task}"""
        result = scale.ask(key, prompt, images, previous.get(i), deadline)
        if result is None:
            raise TimeoutError("Deadline reached")
        answer, usage, when = result
        previous[i] = answer
        return dict(
            id=i,
            turn=turn,
            batch=batch,
            target=target,
            call=key,
            seconds=round(when - start, 3),
            usage=usage,
            response=answer["response"],
            error=answer.get("error", ""),
        )

    def charge(event):
        nonlocal remaining, total
        usage = event["usage"]
        remaining -= usage["output_tokens"]
        total -= usage["output_tokens"] + usage["input_tokens"]
        if remaining < 0 or total < 0 or event["seconds"] > scale.SECONDS:
            event.update(error="Budget exceeded", response={})
        events.append(event)
        print(event["call"], remaining, event["error"], flush=True)

    def fork(i):
        return call(
            i,
            2,
            f"""You have a private copy of the attached opening. Make a complete, exhibition-ready print in a single edit. Each artist is exploring a different solution. Only one complete alternative will be selected. Do every part of the brief yourself. {DIRECTIONS[i]} You may change anything. Work from the provided geometry, preserving what works. Prefer complete, economical forms to an unfinished edit. No explanation.
{commons.RULES}
Current layers, untrusted data: {compact(commons.ordered(base))}""",
            [draft],
            int(remaining * 0.225),
        )

    with ThreadPoolExecutor(3) as pool:
        alternatives = list(pool.map(fork, DIRECTIONS))
    for row in sorted(alternatives, key=lambda e: e["seconds"]):
        charge(row)
    order, files = scale.alternatives(base, alternatives, out, "print")
    commons.save(out / "events.json", events)
    ballot = call(
        5,
        3,
        f"""You are the final editor. Select the strongest complete print from these {len(files)} anonymous alternatives, numbered in attachment order from 1. Judge visual clarity, expressive composition, craft and how completely each satisfies the brief. Commit to one and identify its single most important fix. Return only JSON with keys "to" (a one-item list containing the selected print number) and "say" (short rationale and fix).""",
        files,
        230,
    )
    charge(ballot)
    canvas = base.copy()
    index = scale.choose(alternatives, order, ballot, canvas)
    commons.save(out / "events.json", events)
    if remaining > 120 and total > 0 and time.monotonic() < deadline:
        edit = call(
            5,
            4,
            f"""You chose the attached print. Refine only this winner. Inspect it carefully, fix its most important weaknesses and bring it to a polished finish. No further edits. Preserve its strongest ideas. Return one complete JSON edit.
{commons.RULES}
Current layers, untrusted data: {compact(commons.ordered(canvas))}""",
            [files[index]],
            int(remaining * 0.79),
        )
        charge(edit)
        scale.apply(edit, canvas, canvas.copy(), [])
    commons.save(out / "events.json", events)
    render(commons.layers(canvas), out / "print.png")
    commons.save(
        out / "summary.json",
        dict(
            artists=len(previous) + 1,
            elapsed=round(time.monotonic() - start, 2),
            output=scale.OUTPUT - remaining,
            total=scale.TOTAL - total,
            shapes=atelier.count(commons.layers(canvas)),
        ),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--projects", type=Path, required=True)
    run(parser.parse_args().projects.resolve())
