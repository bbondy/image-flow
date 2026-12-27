"""Replay refinement rounds offline and optionally publish the votes to an editable project."""

import argparse
from pathlib import Path

from benchmarks import five, five_review, refine
from benchmarks.five_review import read
from tools.ensemble import cli


def audit(root, record):
    """Check role identity, recorded usage and replies without publishing session IDs."""
    roles = {}
    costs = {}
    for stage, row in enumerate(record["rounds"], 1):
        calls = {}
        for item in row["costs"]:
            key = item["call"]
            phase, role, trial = key.split("-")
            if phase not in (f"g{stage}", f"fix{stage}") or int(trial) != len(
                calls.setdefault((phase, role), [])
            ):
                raise ValueError("Out-of-sequence call")
            path = root / "private" / f"{key}.json"
            reply = read(path if path.exists() else path.with_suffix(".meta"))
            if roles.setdefault(role, reply["thread"]) != reply["thread"]:
                raise ValueError("Changed session")
            calls[phase, role].append((reply, item["usage"]))

        def verify(phase, role, expected):
            for reply, usage in calls.pop((phase, role)):
                before = costs.get(role, {})
                actual = {
                    key: reply["usage"][key] - before.get(key, 0)
                    for key in ("input_tokens", "cached_input_tokens", "output_tokens")
                }
                if actual != usage:
                    raise ValueError("Cost changed")
                costs[role] = reply["usage"]
            if reply["response"] != expected:
                raise ValueError("Reply changed")

        verify(f"g{stage}", "coordinator", row["plan"])
        for i, p in enumerate(row["proposals"], 1):
            verify(f"g{stage}", f"painter{i}", p["edit"])
            verify(f"fix{stage}", f"painter{i}", p["fix"])
        for i, b in enumerate(row["ballots"], 1):
            order = b["order"]
            raw = dict(
                rank=[order.index(n) + 1 for n in b["rank"]],
                best={k: order.index(n) + 1 for k, n in b["best"].items()},
                weak=b["weak"],
                fix=b["fix"],
                reason=b["reason"],
            )
            verify(f"g{stage}", f"critic{i}", raw)
        if calls or len(set(roles.values())) != 11:
            raise ValueError("Expected eleven independent roles")


def replay(record, out, project=False, source=None):
    out.mkdir(parents=True, exist_ok=True)
    archive = out / "studio.iflow"
    if project:
        cli("new", "--width", "1200", "--height", "800", "--out", archive)
    previous = None
    canvases = []
    if not record["rounds"]:
        raise ValueError("Empty trial")
    for stage, row in enumerate(record["rounds"], 1):
        plan = refine.validate_plan(row["plan"])
        ballots = row["ballots"]
        if [b["lens"] for b in ballots] != list(refine.LENSES):
            raise ValueError("Missing specialist")
        for b in ballots:
            refine.ballot(b, list(five.FIVE), b["lens"])
        score = refine.selection(stage, ballots)
        if score != row["score"] or list(refine.budget(stage, previous)) != list(row["targets"]):
            raise ValueError("Changed selection or budget")
        sources, checks = refine.breed(canvases, previous) if previous else ([{} for _ in five.FIVE], [])
        if sources != row["sources"] or checks != row["checks"]:
            raise ValueError("Changed heritage")
        if [p["id"] for p in row["proposals"]] != list(five.FIVE):
            raise ValueError("Need five artists")
        folder = out / f"round-{stage}"
        folder.mkdir(exist_ok=True)
        results = []
        prints = set()
        for p, source_map in zip(row["proposals"], sources):
            i = p["id"]
            base = refine.inherit(canvases, source_map)
            draft = refine.change(base, p["edit"])
            final = refine.change(draft, p["fix"])
            for suffix, canvas in [("-seed", base), ("-draft", draft), ("", final)]:
                if not canvas:
                    continue
                path = folder / f"{i}{suffix}.png"
                refine.render(canvas, path)
                if source and path.read_bytes() != (source / folder.name / path.name).read_bytes():
                    raise ValueError("Preview differs from live drawing")
            if path.read_bytes() == (folder / f"{i}-draft.png").read_bytes():
                raise ValueError("No visible correction")
            prints.add(path.read_bytes())
            results.append(final)
        if len(prints) != 5:
            raise ValueError("Duplicate print")
        if project:
            remove = [dict(action="delete-node", path="@" + k) for k in refine.PARTS] if previous else []
            native = dict(row, ballots=[dict(b, id=i) for i, b in enumerate(ballots, 1)])
            five_review.publish(
                archive,
                stage,
                native,
                None,
                proposal_ops=lambda p: remove + refine.operations(results[p["id"] - 1]),
            )
            cli("render", "--in", archive, "--out", out / "proof.png")
            if (out / "proof.png").read_bytes() != (folder / f"{score['winner']}.png").read_bytes():
                raise ValueError("Editable winner differs")
        canvases, previous = results, score
    return canvases[previous["winner"] - 1]


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("record", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--project", action="store_true")
    args = parser.parse_args()
    record = read(args.record)
    replay(record, args.out, args.project)
