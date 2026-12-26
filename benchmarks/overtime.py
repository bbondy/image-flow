"""Finish the original solo thread without a deadline, keeping both token caps."""

import argparse
import json
from pathlib import Path
import time

from benchmarks import atelier, commons, scale
from benchmarks.atelier import render


def run(root):
    original = root / "1"
    if not (original / "summary.json").exists():
        raise ValueError("Wait for the timed run to complete")
    timed = json.loads((original / "events.json").read_text())
    if timed[-1]["seconds"] <= scale.SECONDS and len(timed) == 4:
        raise ValueError("The original run already finished in time")
    out = root / "overtime"
    out.mkdir()
    atelier.WORK = root / "answers"
    canvas, notes, events = {}, [], []
    previous = None
    remaining, total = scale.OUTPUT, scale.TOTAL
    # Reuse every reply, including the one that finished after the cutoff.
    # Do not count the intervening wait for an operator as drawing time.
    start = time.monotonic() - timed[-1]["seconds"]
    for turn in range(1, 5):
        if remaining <= 0 or total <= 0:
            break
        key = f"session-1-1-{turn}"
        if turn <= len(timed):
            event = timed[turn - 1].copy()
            path = atelier.WORK / (key + ".json")
            previous = json.loads((path if path.exists() else path.with_suffix(".meta")).read_text())
            if event["error"] == "Budget exceeded":
                event.update(
                    response=previous.get("response", {}), error="" if path.exists() else "Invalid JSON"
                )
        else:
            target = max(40, int(remaining / (5 - turn) * 0.86))
            prompt = scale.prompt(1, 1, turn, canvas, notes, remaining, target, 4, scale.load_brief(root))
            prompt += "\nThe deadline has been lifted for this continuation. All other rules and token limits still apply."
            images = []
            if canvas:
                images = [out / f"before-{turn}.png"]
                render(commons.layers(canvas), images[0])
            previous, usage, when = scale.ask(key, prompt, images, previous, float("inf"))
            event = dict(
                id=1,
                turn=turn,
                batch=turn,
                target=target,
                seconds=round(when - start, 3),
                usage=usage,
                response=previous["response"],
                error=previous.get("error", ""),
            )
        remaining -= event["usage"]["output_tokens"]
        total -= event["usage"]["output_tokens"] + event["usage"]["input_tokens"]
        if remaining < 0 or total < 0:
            event.update(error="Budget exceeded", response={})
        scale.apply(event, canvas, canvas.copy(), notes)
        if turn <= len(timed) and event["seconds"] <= scale.SECONDS and event != timed[turn - 1]:
            raise ValueError("Timed prefix differs")
        events.append(event)
        commons.save(out / "events.json", events)
        render(commons.layers(canvas), out / "print.png")
        print(turn, remaining, event["error"], flush=True)
    commons.save(
        out / "summary.json",
        dict(
            artists=1,
            elapsed=events[-1]["seconds"],
            output=scale.OUTPUT - remaining,
            total=scale.TOTAL - total,
            shapes=atelier.count(commons.layers(canvas)),
        ),
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--projects", type=Path, required=True)
    run(parser.parse_args().projects.resolve())
