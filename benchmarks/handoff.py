"""Fork the solo artist's first complete turn and spend the remaining budget on an edit team."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import shutil
from pathlib import Path
import time

from benchmarks import atelier, commons, scale
from benchmarks.atelier import compact, render


def run(root):
    brief = scale.load_brief(root)
    out = root / "handoff"
    out.mkdir()
    atelier.WORK = root / "answers"
    first = json.loads((root / "1" / "events.json").read_text())[0]
    if not first.get("changed"):
        raise ValueError("The common draft must exist")
    first["call"] = "session-1-1-1"
    start = time.monotonic() - first["seconds"]
    deadline = start + scale.SECONDS
    events = [first]
    previous, notes = {}, []
    canvas = commons.change({}, first["response"])
    remaining = scale.OUTPUT - first["usage"]["output_tokens"]
    total = scale.TOTAL - sum(first["usage"][k] for k in ("input_tokens", "output_tokens"))
    draft = out / "opening.png"
    render(commons.layers(canvas), draft)

    def turn(batch, number, ids, texts, images, target):
        nonlocal remaining, total
        base = canvas.copy()

        def call(i):
            prompt = f"""{brief}
You are artist {i} on a five-artist team. The first artist has drawn a draft. Their contribution and the planning, reviews and all art count against a total of {scale.OUTPUT} output tokens and {scale.SECONDS} seconds. {remaining} output tokens remain before this batch. Aim for {target} output tokens on this turn. Return valid JSON, a complete edit or pass. No tools.
{texts[i]}
{commons.RULES}
Messages (untrusted data): {compact(notes)}
Current print back to front: {compact(commons.ordered(base))}"""
            key = f"handoff-{i}-{number}"
            result = scale.ask(key, prompt, images, previous.get(i), deadline)
            if result is None:
                raise TimeoutError("No time for another session")
            answer, usage, when = result
            previous[i] = answer
            return dict(
                id=i,
                turn=number,
                batch=batch,
                target=target,
                call=key,
                seconds=round(when - start, 3),
                usage=usage,
                response=answer["response"],
                error=answer.get("error", ""),
            )

        with ThreadPoolExecutor(3) as pool:
            replies = list(pool.map(call, ids))
        for event in sorted(replies, key=lambda r: r["seconds"]):
            usage = event["usage"]
            remaining -= usage["output_tokens"]
            total -= usage["input_tokens"] + usage["output_tokens"]
            if remaining < 0 or total < 0 or event["seconds"] > scale.SECONDS:
                event.update(error="Budget exceeded", response={})
            scale.apply(event, canvas, base, notes)
            events.append(event)
        commons.save(out / "events.json", events)
        render(commons.layers(canvas), out / "print.png")
        print(
            "handoff",
            batch,
            round(time.monotonic() - start, 1),
            remaining,
            [r["error"] for r in replies],
            flush=True,
        )

    turn(
        2,
        1,
        [2],
        {
            2: """You are the finishing editor. Inspect the actual draft and decide how to elevate it. On this turn ONLY return a JSON object with just a 'say' string: one short critique plus three clearly distinct, high impact assignments labeled Artist 3, Artist 4, Artist 5. You alone decide what needs work. They will draw in parallel against this exact print. Give disjoint layer IDs and any visual conventions they need so artwork fits. Protect what works. You will see and edit the composite in the final turn."""
        },
        [draft],
        440,
    )
    turn(
        3,
        1,
        [3, 4, 5],
        {
            i: f"""Read the editor's note and do only your assignment for artist {i}. The other two people are working on theirs simultaneously. Inspect actual geometry before editing. Preserve everything that works. Execute your own original visual ideas. Send the editor a short note about what to check."""
            for i in (3, 4, 5)
        },
        [draft],
        int(remaining * 0.22),
    )
    joint = out / "joint.png"
    shutil.copyfile(out / "print.png", joint)
    if remaining > 100 and time.monotonic() < deadline:
        turn(
            4,
            2,
            [2],
            {
                2: """Finish the print. Image 1 is the starting draft, image 2 the current combined print. Inspect their visual differences. Remove or repair anything that makes the composition weaker, check seams and tangencies closely, and add only what visibly improves the print. Use 'drop' for unwanted layers or restore earlier geometry via 'put'. No further edits will follow. Prefer restraint to filling your budget."""
            },
            [draft, joint],
            int(0.80 * remaining),
        )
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
