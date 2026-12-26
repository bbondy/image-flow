"""Compare the complete over-budget solo edit against the same final team prints."""

import argparse
from pathlib import Path

from benchmarks import commons, scale_review as review


def run(root, prior, out):
    record = review.read(prior)
    if "extra" in record or "overtime" not in record["runs"]:
        raise ValueError("Expected a capped solo continuation")
    if review.capture(root, list(record["runs"]))["runs"] != record["runs"]:
        raise ValueError("Live trial and public record differ")
    last = record["runs"]["overtime"]["events"][-1]
    reply = review.read(root / "answers" / f'session-1-1-{last["turn"]}.json')
    record["extra"] = reply["response"]
    out.mkdir(parents=True)
    review.replay(record, out)
    names = [name for name in record["runs"] if name not in ("1", "overtime")] + ["full"]
    ballots = review.judge(root, names, record["brief"], "uncapped", out)
    record["panels"].append(dict(label="Full solo", ballots=ballots))
    commons.save(out / "record.json", record)
    review.gallery(record, out)
    print(review.ratings(ballots))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    parser.add_argument("prior", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument(
        "--judge", action="store_true", required=True, help="Run a new blind panel using Codex"
    )
    args = parser.parse_args()
    run(args.root.resolve(), args.prior, args.out)
