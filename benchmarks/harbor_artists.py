"""Collect independent design decisions for the harbor. Only --live calls Codex."""

import argparse
import json
from pathlib import Path

from benchmarks import flood
from tools.ensemble import parallel

WORK = flood.ROOT / "build/harbor-artists"
ROLES = "home orchard mill market beacon cistern shrine workshop".split()
ROOFS = "spire dome gable terrace".split()
PAINT = "coral honey ivory jade blue".split()


def prompt(i, neighbors, disaster):
    return f"""You have plot {i} on a terraced island shared by 100 independent artists. Grow a thriving seaside civilization. You choose what it needs. The printmaker draws your blueprint. Address a concrete local need and make an original tiny detail. Plot altitude {i//20} of 4 (0 is waterfront).
Public neighbors and their advice: {neighbors}
{disaster}
Only JSON. Pick one of each: use {'/'.join(ROLES)}, roof {'/'.join(ROOFS)}, paint {'/'.join(PAINT)}, height 1..4 stories, motif arch/star/moon/cross/diamond/stripe, priority food/water/light/shelter. Give a specific short name, reason and constructive advice to your right neighbor. Limit each sentence to 12 words. Example keys: {{"name":"...","use":"...","roof":"...","paint":"...","height":2,"motif":"...","priority":"...","why":"...","advice":"..."}}. No tools."""


def wave(day, previous):
    jobs = []
    for i in range(100):
        if not previous:
            nearby, event = "No buildings yet.", "Day 1. Blank canvas."
        else:
            nearby = json.dumps([previous[j] for j in ((i - 1) % 100, i, (i + 1) % 100)])
            event = (
                "Day 4. You are a new artist. These are public blueprints left, center (yours), right. "
                "A storm destroyed the two lowest terraces. Rebuild them. Higher plots should help. "
                "Accept or challenge your left neighbor's advice in why. Keep useful features."
            )
        jobs.append((f"d{day}-{i:02}", prompt(i, nearby, event)))
    return [item["response"] for item in parallel(jobs, flood.ask)]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--live", action="store_true", required=True, help="Up to 200 ephemeral Codex calls"
    )
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    flood.WORK = WORK
    (WORK / "empty").mkdir(exist_ok=True, parents=True)
    initial = wave(1, [])
    args.out.write_text(json.dumps([initial, wave(4, initial)], ensure_ascii=False, indent=2) + "\n")
