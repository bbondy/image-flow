"""Make a portable coordinator notebook from criticism and optional human choices."""

import argparse
from collections import Counter
import json
from pathlib import Path

from benchmarks import commons


def learn(records, preferences=(), panels=()):
    keep = []
    avoid = []
    counts = Counter()
    for record in records:
        for row in record["rounds"]:
            best = row["score"]["winner"]
            for b in row["ballots"]:
                if b["rank"][0] == best:
                    keep.append(b["reason"][:200])
                    avoid.append(b["fix"][:200])
                    counts[b["weak"]] += 1
    comparisons = []
    for panel in panels:
        for mode, row in panel.items():
            winner = row["score"]["winner"]
            reason = next(v["reason"] for v in row["ballots"] if v["rank"][0] == winner)
            comparisons.append(dict(mode=mode, winner=winner, technique=reason[:200]))
    human = []
    for choice in preferences:
        if choice["approach"] not in ("solo", "team", "refined", "extended"):
            raise ValueError("Unknown approach")
        human.append(
            dict(
                subject=choice["subject"][:50],
                approach=choice["approach"],
                mode=choice.get("mode", "unknown")[:12],
                why=choice["why"].strip()[:240],
            )
        )
    return dict(
        comparisons=comparisons[-10:],
        techniques=keep[-8:],
        repairs=avoid[-8:],
        weak_layers=dict(counts),
        human_preferences=human[-12:],
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    parser.add_argument("records", type=Path, nargs="*")
    parser.add_argument("--preferences", type=Path)
    parser.add_argument("--panels", type=Path, nargs="+", default=[])
    args = parser.parse_args()
    votes = json.loads(args.preferences.read_text()) if args.preferences else []
    commons.save(
        args.out,
        learn(
            [json.loads(p.read_text()) for p in args.records],
            votes,
            [json.loads(p.read_text()) for p in args.panels],
        ),
    )
