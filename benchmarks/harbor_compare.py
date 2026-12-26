"""Compare coordination on a fixed 30-plot service selection task."""

import argparse
from collections import Counter
import json
from pathlib import Path

from benchmarks import flood
from benchmarks.harbor_artists import ROLES
from tools.ensemble import parallel

BASE = Path(__file__).parent / "runs" / "harbor"
GOAL = f"""Grow a thriving seaside civilization on 30 plots across one waterfront. Uses: {', '.join(ROLES)}. Pick services so the town can meet many different needs. No tools. Return only JSON."""
ASK = """ Give your first choice, plus two distinct alternatives you would accept if peers object. Only {"choices":["...","...","..."],"advice":"one short sentence to your right neighbor"}."""


def negotiate(agents):
    # The left neighbor objects to adjacent repeats. A public ledger lets
    # any contributor spot over-supplied services and switch to a fallback.
    plan = [o["choices"][0] for o in agents]
    changes = []
    for turn in range(3):
        for i, artist in enumerate(agents):
            old = plan[i]
            counts = Counter(plan)
            counts[old] -= 1
            near = [plan[i - 1], plan[(i + 1) % len(plan)]]

            def cost(use):
                return counts[use] + 2 * near.count(use)

            best = min(artist["choices"], key=cost)
            if cost(best) < cost(old):
                changes.append(dict(turn=turn, plot=i, before=old, after=best, peers=near))
                plan[i] = best
    return plan, changes


def collect():
    flood.WORK = flood.ROOT / "build" / "harbor-comparison"
    (flood.WORK / "empty").mkdir(exist_ok=True, parents=True)
    solo = flood.ask(
        ("solo", GOAL + ' You have all 30 plots. Return {"uses":[...]} with exactly 30 strings.')
    )["response"]["uses"]
    records = {"solo": solo}
    for arm in ["blind", "ledger", "review", "replacement"]:
        artists = []
        for start in range(0, 30, 3):
            jobs = []
            for i in range(start, start + 3):
                context = ""
                if arm == "ledger":
                    context = (
                        f" Earlier public commitments: {dict(Counter(o['choices'][0] for o in artists))}."
                    )
                elif arm == "review":
                    before = records["blind"]
                    context = f" Review your existing choice {before[i]['choices'][0]} given advice from the left: {before[i-1]['advice']}."
                elif arm == "replacement":
                    plan, _ = negotiate(records["review"])
                    context = f" You inherit plot {i}. Previous public plan (zero indexed): {plan}. Preserve useful services."
                jobs.append((f"{arm}-{i}", GOAL + f" You have plot {i}, no other plots." + context + ASK))
            artists.extend(item["response"] for item in parallel(jobs, flood.ask))
        records[arm] = artists
    (BASE / "choices.json").write_text(json.dumps(records, indent=2, ensure_ascii=False) + "\n")


def measure(records):
    plan, changes = negotiate(records["review"])
    arms = {
        "solo": records["solo"],
        **{k: [o["choices"][0] for o in records[k]] for k in ["blind", "ledger", "review", "replacement"]},
        "negotiated": plan,
    }
    scores = {}
    for arm, uses in arms.items():
        if len(uses) != 30 or set(uses) - set(ROLES):
            raise ValueError((arm, uses))
        scores[arm] = dict(
            services=len(set(uses)),
            largest=max(Counter(uses).values()),
            adjacent=sum(a == b for a, b in zip(uses, uses[1:] + uses[:1])),
        )
    kept = sum(a == b for a, b in zip(plan, arms["replacement"]))
    return dict(arms=arms, scores=scores, changes=changes, retained=kept)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--live", action="store_true", help="Collect 121 Codex responses. Default is offline."
    )
    if parser.parse_args().live:
        collect()
    result = measure(json.loads((BASE / "choices.json").read_text()))
    print(result["scores"], result["retained"])
    (BASE / "scores.json").write_text(json.dumps(result, indent=2) + "\n")
