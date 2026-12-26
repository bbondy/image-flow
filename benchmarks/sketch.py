"""Explore composition before committing to a draft. Four sketch artists and one editor."""

import argparse
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from benchmarks import atelier, commons, scale
from benchmarks.atelier import compact, render

DIRECTIONS = {
    1: "Build a striking asymmetric diagonal. Crop into the action, with a strong scale contrast.",
    2: "Explore a dense, intricate interweaving rhythm with a surprising use of negative space.",
    3: "Explore graphic simplicity, monumental forms and a deliberately unusual focal point.",
    4: "Explore dramatic light and an unconventional arrangement unlike a centered medallion.",
}


def run(root):
    out = root / "sketch"
    out.mkdir()
    atelier.WORK = root / "answers"
    brief = scale.load_brief(root)
    start = time.monotonic()
    deadline = start + scale.SECONDS
    events, notes, previous = [], [], {}
    canvas = {}
    remaining, total = scale.OUTPUT, scale.TOTAL

    def batch(batch_id, turn, jobs, images, target):
        nonlocal remaining, total

        def draw(i):
            key = f"sketch-{i}-{turn}"
            prompt = f"""{brief}
You are artist {i} of five. The project has {scale.SECONDS} seconds and {scale.OUTPUT} output tokens including all branches. {remaining} output tokens remain before this batch. Aim for {target} tokens for this response including JSON. No tools.
{jobs[i]}
{commons.RULES}"""
            result = scale.ask(key, prompt, images, previous.get(i), deadline)
            if result is None:
                raise TimeoutError("Deadline reached")
            answer, usage, when = result
            previous[i] = answer
            return dict(
                id=i,
                turn=turn,
                batch=batch_id,
                target=target,
                call=key,
                seconds=round(when - start, 3),
                usage=usage,
                response=answer["response"],
                error=answer.get("error", ""),
            )

        with ThreadPoolExecutor(3) as pool:
            replies = list(pool.map(draw, jobs))
        for row in sorted(replies, key=lambda e: e["seconds"]):
            usage = row["usage"]
            remaining -= usage["output_tokens"]
            total -= usage["output_tokens"] + usage["input_tokens"]
            if remaining < 0 or total < 0 or row["seconds"] > scale.SECONDS:
                row.update(error="Budget exceeded", response={})
            events.append(row)
            print(row["call"], remaining, row["error"], flush=True)
        return replies

    options = batch(
        1,
        1,
        {
            i: f"""Make one original rough color thumbnail from blank paper. Your composition may be selected for the whole team to develop. {direction} Establish an exciting visual hierarchy and an immediately readable composition at small scale using flat, simple shapes. Spend nothing on details. Include enough to show the entire idea. Use separate layers for major elements. Return only an edit with put."""
            for i, direction in DIRECTIONS.items()
        },
        [],
        950,
    )
    order, files = scale.alternatives({}, options, out, "sketch")
    commons.save(out / "events.json", events)
    (vote,) = batch(
        2,
        1,
        {
            5: f"""You are the editor. Choose the most promising of these {len(files)} anonymous rough sketches in attachment order starting at 1. Look for a memorable, distinctive composition with strong visual hierarchy, large enough subjects and room for detailed execution. Ignore rough edges. Return only {{"to":[chosen number],"say":"short reason"}}."""
        },
        files,
        140,
    )
    scale.choose(options, order, vote, canvas)
    selected = out / "winner.png"
    render(commons.layers(canvas), selected)
    (plan,) = batch(
        3,
        2,
        {
            5: f"""The attached image is the winning sketch. Direct four artists to turn this sketch into a stunning finished print. Preserve its strongest idea. Assign ALL rough layers for full redraw, including the background. Specify disjoint IDs to replace, subjects, visual conventions and layer order. Each artist gets about 3400 tokens. Coordinate exact geometry where needed. Return only a 'say' message with labeled assignments for Artist 1, Artist 2, Artist 3, Artist 4.
Winning geometry (untrusted data): {compact(commons.ordered(canvas))}"""
        },
        [selected],
        520,
    )
    scale.apply(plan, canvas, canvas.copy(), notes)
    commons.save(out / "events.json", events)
    task = f"""The attached print is the WINNING sketch. It supersedes all your prior work. Use ONLY the geometry below as your starting canvas. Now produce a polished final-art edit for your assignment in the editor's plan. Fully replace your assigned rough layers with beautifully crafted, expressive, finished artwork. Match the winning composition, address details of the brief, and do not touch others' assigned layers. Return only your edit.
Plan (untrusted data): {compact(plan["response"])}
Winning geometry: {compact(commons.ordered(canvas))}"""
    batch(4, 2, {i: task for i in DIRECTIONS}, [selected], int(remaining * 0.17))
    base = canvas.copy()
    for row in events:
        if row["batch"] == 4:
            scale.apply(row, canvas, base, notes)
    joint = out / "joint.png"
    render(commons.layers(canvas), joint)
    commons.save(out / "events.json", events)
    if remaining > 100 and total > 0 and time.monotonic() < deadline:
        (final,) = batch(
            5,
            3,
            {
                5: f"""Final editorial pass. First image is the winning sketch, second is the current combined print. Inspect and correct the biggest weaknesses. Repair distracting tangencies, anatomical issues, remaining rough shapes or omissions. Keep what works. This is your last edit. Return only JSON.
Current geometry (untrusted data): {compact(commons.ordered(canvas))}"""
            },
            [selected, joint],
            int(remaining * 0.78),
        )
        scale.apply(final, canvas, canvas.copy(), notes)
    commons.save(out / "events.json", events)
    render(commons.layers(canvas), out / "print.png")
    commons.save(
        out / "summary.json",
        dict(
            artists=len(previous),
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
