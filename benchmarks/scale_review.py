"""Blind review, offline verification and export for the Moonpool experiment."""

import argparse
import base64
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import json
import math
from pathlib import Path
import random
import shutil
import tempfile

from benchmarks import atelier, commons, scale
from benchmarks.atelier import compact, render


def read(path):
    return json.loads(path.read_text())


def artist_count(name):
    if name in {str(n) for n in scale.SIZES}:
        return int(name)
    if name in ("explore", "handoff", "sketch"):
        return 5
    if name == "overtime":
        return 1
    raise ValueError("Unknown trial")


def branches(events, early=False):
    """Reapply each isolated edit to the common opening, including the alternatives."""
    batch = 1 if early else 2
    vote = next(e for e in events if e["batch"] == batch + 1)
    options = {e["id"]: e for e in events if e["batch"] == batch and e["error"] in ("", "Alternative")}
    order = sorted(options)
    random.Random(512).shuffle(order)
    (selected,) = vote["response"]["to"]
    if vote["order"] != order or type(selected) != int or not 1 <= selected <= len(order):
        raise ValueError("Invalid ballot or option order")
    result = {}
    for j, i in enumerate(order, 1):
        row = options[i]
        if (j == selected) != bool(row.get("changed")):
            raise ValueError("Chosen alternative differs from editor selection")
        base = {} if early else commons.change({}, events[0]["response"])
        edits = commons.accept(base, base.copy(), row["response"])
        if not edits:
            raise ValueError("Empty alternative")
        prefix = [] if early else [events[0]]
        key = "thumbnail" if early else "branch"
        result[key + str(j)] = prefix + [dict(row, changed=edits, error="")]
    return result


def audit(events, n, mode="standard"):
    """Match the published record to the legal turn order, including failed turns."""
    if not events:
        raise ValueError("Missing run")
    if mode == "handoff":
        plan = [(1, [1]), (1, [2]), (1, [3, 4, 5]), (2, [2])]
    elif mode == "sketch":
        plan = [(1, [1, 2, 3, 4]), (1, [5]), (2, [5]), (2, [1, 2, 3, 4]), (3, [5])]
        branches(events, True)
    elif mode == "explore":
        plan = [(1, [1]), (1, [2, 3, 4]), (1, [5]), (2, [5])]
        branches(events)
    else:
        plan = list(scale.schedule(n))
    spent = total = 0
    actors = set()
    seen = set()
    for event in events:
        key = (event["id"], event["turn"])
        if key in seen or not 1 <= key[0] <= n:
            raise ValueError("Duplicate turn or invalid artist")
        seen.add(key)
        if not 1 <= event["batch"] <= len(plan):
            raise ValueError("Unknown batch")
        turn, ids = plan[event["batch"] - 1]
        if turn != key[1] or key[0] not in ids:
            raise ValueError("Unexpected turn order")
        if not math.isfinite(event["seconds"]) or event["seconds"] < 0:
            raise ValueError("Invalid elapsed time")
        actors.add(event["id"])
        usage = event["usage"]
        if any(type(v) != int or v < 0 for v in usage.values()):
            raise ValueError("Invalid usage")
        if usage["cached_input_tokens"] > usage["input_tokens"]:
            raise ValueError("Cached usage exceeds input")
        spent += usage["output_tokens"]
        total += usage["input_tokens"] + usage["output_tokens"]
        over = (
            total > scale.TOTAL
            or spent > scale.OUTPUT
            or (mode != "overtime" and event["seconds"] > scale.SECONDS)
        )
        if over != (event["error"] == "Budget exceeded"):
            raise ValueError("Unaccounted budget violation")
        if event["error"] and event.get("changed"):
            raise ValueError("Rejected edits cannot enter the print")
    if any(a["batch"] > b["batch"] or a["seconds"] > b["seconds"] for a, b in zip(events, events[1:])):
        raise ValueError("Out of order events")
    stats = commons.totals(events)
    stats["artists"] = len(actors)
    # commons.references uses an ID range specific to its earlier 30-peer trial.
    stats.pop("addressed")
    stats["admitted_total"] = sum(
        e["usage"]["input_tokens"] + e["usage"]["output_tokens"]
        for e in events
        if e["error"] != "Budget exceeded"
    )
    stats["last_admitted"] = max(
        (e["seconds"] for e in events if e["error"] != "Budget exceeded"), default=0
    )
    stats["errors"] = dict(Counter(e["error"] for e in events if e["error"]))
    stats["edits"] = sum(bool(e.get("changed")) for e in events)
    if actors != set(range(1, n + 1)):
        raise ValueError(f"Only {len(actors)} of {n} sessions replied")
    return stats


def capture(root, names):
    record = dict(
        brief=scale.load_brief(root),
        rules=commons.RULES,
        seconds=scale.SECONDS,
        output=scale.OUTPUT,
        total=scale.TOTAL,
        runs={},
    )
    sessions = set()
    shared = None
    for name in names:
        directory = root / name
        events = read(directory / "events.json")
        group = read(directory / "summary.json")
        n = artist_count(name)
        if group["artists"] != n:
            raise ValueError(f"{name}: expected {n} artists")
        if name in ("handoff", "explore") and (
            events[0].get("call") != "session-1-1-1"
            or {k: v for k, v in events[0].items() if k != "call"} != record["runs"]["1"]["events"][0]
        ):
            raise ValueError("The opening must match")
        peers, usage = {}, {}
        for event in events:
            i, turn = event["id"], event["turn"]
            key = event.get("call", f"{'artist' if n==100 else 'session'}-{n}-{i}-{turn}")
            path = root / "answers" / (key + ".json")
            data = read(path if path.exists() else path.with_suffix(".meta"))
            if not data["prompt"].startswith(record["brief"] + "\n"):
                raise ValueError("Artist received a different brief")
            prior = usage.get(i, {})
            if any(data["usage"][k] - prior.get(k, 0) != v for k, v in event["usage"].items()):
                raise ValueError("Session usage does not match the record")
            usage[i] = data["usage"]
            if event["error"] != "Budget exceeded" and event["response"] != data.get("response", {}):
                raise ValueError("Response differs from session output")
            if peers.setdefault(i, data["thread"]) != data["thread"]:
                raise ValueError("Artist changed session")
        if name == "1":
            shared = peers[1]
        allowed = {shared} if name in ("handoff", "overtime", "explore") else set()
        if len(set(peers.values())) != n or sessions.intersection(peers.values()) != allowed:
            raise ValueError("Expected independent sessions")
        sessions.update(peers.values())
        stats = audit(events, n, name)
        if (
            stats["output_tokens"] != group["output"]
            or stats["output_tokens"] + stats["input_tokens"] != group["total"]
        ):
            raise ValueError("Usage mismatch")
        record["runs"][name] = dict(stats=stats, events=events)
    return record


def orders(names, seed=103):
    """Each print appears once in each slot, then balance reversed orders."""
    names = list(names)
    random.Random(seed).shuffle(names)
    for i in range(8 if len(names) == 2 else len(names)):
        i %= len(names)
        row = names[i:] + names[:i]
        yield row
        if len(row) > 2:
            yield row[::-1]


def judge(folder, names, prompt, tag="review", prints=None):
    """Fresh threads, anonymized input paths, no shared memory, no access to the score sheet."""
    atelier.WORK = folder / "judges" / tag
    question = f"""You are a juror at a fine-art print exhibition. Inspect the attached anonymous artworks in order, numbered 1 through {len(names)}. Evaluate each solely on the art, using this brief:
{prompt}
Consider visual storytelling and distinctiveness, anatomical clarity, overall composition and contrast, precision and finish. Do not reward complexity alone. Ignore order and filenames. Do not use tools or search. Return JSON only: {{"rank":[numbers from best to worst, each exactly once],"reason":"a brief specific visual reason for your preference, under 55 words"}}."""

    def ballot(job):
        k, order = job
        with tempfile.TemporaryDirectory() as tmp:
            files = []
            for j, name in enumerate(order, 1):
                target = Path(tmp) / f"image-{j}.png"
                shutil.copyfile(prints / f"{name}.png" if prints else folder / name / "print.png", target)
                files.append(target)
            key = f"artist-vote-{k}"
            # Do not reuse a cached verdict after an image or order changes.
            cache = atelier.WORK / (key + ".json")
            if cache.exists():
                raise FileExistsError(cache)
            call = atelier.ask(key, question, files)
            answer = call["response"]
            if sorted(answer["rank"]) != list(range(1, len(names) + 1)):
                raise ValueError("Incomplete ballot")
            return dict(
                order=order,
                rank=[order[j - 1] for j in answer["rank"]],
                reason=answer["reason"],
                usage=call["usage"],
            )

    with ThreadPoolExecutor(4) as pool:
        return list(pool.map(ballot, enumerate(orders(names))))


def ratings(ballots):
    if not ballots:
        return {}
    ranks = {k: [] for k in ballots[0]["rank"]}
    if len(ranks) < 2:
        raise ValueError("Need at least two candidates")
    for b in ballots:
        if len(b["rank"]) != len(ranks) or set(b["rank"]) != set(ranks):
            raise ValueError("Inconsistent ballot")
        for i, name in enumerate(b["rank"], 1):
            ranks[name].append(i)
    return {k: dict(wins=v.count(1), mean=sum(v) / len(v), votes=len(v)) for k, v in ranks.items()}


def editions(record):
    yield from record["runs"].items()
    if "extra" in record:
        events = list(record["runs"]["overtime"]["events"])
        if events[-1]["error"] != "Budget exceeded":
            raise ValueError("Expected a discarded final solo turn")
        canvas = list(commons.replay(events))[-1]["canvas"]
        final = dict(events[-1], error="", response=record["extra"])
        scale.apply(final, canvas, canvas.copy(), [])
        if not final.get("changed"):
            raise ValueError("The discarded response must contain a valid edit")
        events[-1] = final
        stats = commons.totals(events)
        stats["last_admitted"] = stats["seconds"]
        yield "full", dict(events=events, stats=stats)
    for mode in ("explore", "sketch"):
        if mode in record["runs"]:
            for name, events in branches(record["runs"][mode]["events"], mode == "sketch").items():
                yield name, dict(events=events, stats=commons.totals(events))


def tryout(events, path, early=False):
    """Leave all draft proposals open for a human to compare and publish."""
    from tools.workspace import Client
    from benchmarks import explore, sketch

    start = events[0]
    directions = sketch.DIRECTIONS if early else explore.DIRECTIONS
    version = commons.project(path, [] if early else [start], {1: "artist1"})
    canvas = {} if early else commons.change({}, start["response"])
    for name, rows in branches(events, early).items():
        row = rows[-1]
        _, ops = commons.operations(canvas, row)
        artist = row["id"]
        version = Client(path, f"artist{artist}").call(
            "propose", expect=version, id=name, why=directions[artist], ops=ops
        )["version"]


def replay(record, directory, projects=False):
    directory.mkdir(exist_ok=True, parents=True)
    if "brief" in record:
        if (record["output"], record["total"], record["seconds"]) != (
            scale.OUTPUT,
            scale.TOTAL,
            scale.SECONDS,
        ):
            raise ValueError("Trial limits differ")
        for fork in ("handoff", "explore"):
            if fork not in record["runs"]:
                continue
            first = record["runs"][fork]["events"][0]
            if {k: v for k, v in first.items() if k != "call"} != record["runs"]["1"]["events"][0]:
                raise ValueError("Opening changed")
        if "overtime" in record["runs"]:
            timed = record["runs"]["1"]["events"]
            extended = record["runs"]["overtime"]["events"]
            if len(extended) < len(timed):
                raise ValueError("Missing solo turns")
            for a, b in zip(timed, extended):
                if a["seconds"] <= scale.SECONDS and a != b:
                    raise ValueError("Timed solo prefix changed")
                if a["seconds"] > scale.SECONDS and (a["usage"], a["seconds"]) != (
                    b["usage"],
                    b["seconds"],
                ):
                    raise ValueError("Late reply changed")
        for panel in record.get("panels", []):
            ballots = panel["ballots"]
            candidates = ratings(ballots)
            names = [key for key, _ in editions(record) if key in candidates]
            if (
                len(names) < 2
                or set(names) != set(candidates)
                or [b["order"] for b in ballots] != list(orders(names))
            ):
                raise ValueError("Missing or unbalanced ballots")
    for name, run in editions(record):
        if not name.isalnum():
            raise ValueError("Expected a simple run name")
        events = run["events"]
        stats = (
            run["stats"]
            if name == "full" or name.startswith(("branch", "thumbnail"))
            else audit(events, artist_count(name), name)
        )
        if stats != run["stats"]:
            raise ValueError(f"Metrics changed for {name}")
        canvas = list(commons.replay(events))[-1]["canvas"]
        final = directory / f"{name}.png"
        render(commons.layers(canvas), final)
        if projects:
            project = directory / f"edition-{name}.iflow"
            commons.project(
                project, events, {i: f"artist{i}" for i in range(1, max(e["id"] for e in events) + 1)}
            )
            if project.with_suffix(".png").read_bytes() != final.read_bytes():
                raise ValueError("Editable replay differs from proof")

    if projects and "sketch" in record["runs"]:
        tryout(record["runs"]["sketch"]["events"], directory / "sketches.iflow", True)
    if projects and "explore" in record["runs"]:
        tryout(record["runs"]["explore"]["events"], directory / "compare.iflow")


def gallery(record, directory):
    template = Path(__file__).with_name("scale_review.html").read_text()
    values = []
    bank = {}
    frame = atelier.svg_encoder(directory / "snapshot.svg", bank)
    for name, run in editions(record):
        image = base64.b64encode((directory / f"{name}.png").read_bytes()).decode()
        history = []
        for step in commons.replay(run["events"]):
            layers = commons.layers(step["canvas"])
            history.append(
                dict(
                    frame=frame(layers) if layers else [],
                    seconds=step["seconds"],
                    reports=[
                        {k: row[k] for k in ("id", "changed", "say", "error")} for row in step["reports"]
                    ],
                )
            )
        label = None
        if name.startswith(("branch", "thumbnail")):
            edit = run["events"][-1]
            early = name.startswith("thumbnail")
            mode = "sketch" if early else "explore"
            vote = next(e for e in record["runs"][mode]["events"] if e["batch"] == (2 if early else 3))
            label = f"Draft {name[-1]}" + (
                " · chosen" if vote["order"][vote["response"]["to"][0] - 1] == edit["id"] else ""
            )
        values.append(dict(id=name, stats=run["stats"], image=image, history=history, label=label))
    (directory / "snapshot.svg").unlink(missing_ok=True)
    data = dict(
        title="Moonpool" if record["brief"] == scale.BRIEF else "Print study",
        brief=record["brief"].split("Palette index")[0],
        images=values,
        bank=list(bank),
        panels=[
            dict(label=p["label"], results=ratings(p["ballots"]), ballots=p["ballots"])
            for p in record.get("panels", [])
        ],
    )
    (directory / "index.html").write_text(
        template.replace("/*DATA*/", compact(data).replace("<", "\\u003c"))
    )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="record.json, or the live trial directory with --judge")
    parser.add_argument("out", type=Path)
    parser.add_argument(
        "--judge", action="store_true", help="Send anonymous prints to fresh Codex jurors"
    )
    parser.add_argument("--handoff", action="store_true", help="Include the shared-opening follow-up")
    parser.add_argument(
        "--extend",
        type=Path,
        help="With --judge, compare parallel alternatives and all teams using the prior timed record",
    )
    parser.add_argument("--projects", action="store_true", help="Rebuild native editable histories too")
    args = parser.parse_args()
    if args.extend and not args.judge:
        parser.error("--extend requires --judge")
    args.out.mkdir(parents=True)
    source = args.source.resolve()
    if args.judge:
        names = [str(n) for n in scale.SIZES]
        trials = list(names)
        if args.handoff or args.extend:
            trials.append("handoff")
        if args.extend:
            if (source / "overtime" / "summary.json").exists():
                trials.append("overtime")
            trials.append("explore")
            if (source / "sketch" / "summary.json").exists():
                trials.append("sketch")
        data = capture(source, trials)
        replay(data, args.out, args.projects)
        for n in data["runs"]:
            if (source / n / "print.png").read_bytes() != (args.out / f"{n}.png").read_bytes():
                raise ValueError("Print differs from replay")
        if args.extend:
            prior = read(args.extend)
            panels = prior.pop("panels")
            if len(panels) != 2 or prior != dict(
                data,
                runs={
                    k: v for k, v in data["runs"].items() if k not in ("explore", "overtime", "sketch")
                },
            ):
                raise ValueError("Timed record does not match")
            contestants = [k for k in data["runs"] if k != "1" or "overtime" not in trials]
            data["panels"] = panels + [
                dict(
                    label="Finals",
                    ballots=judge(source, contestants, data["brief"], "extended", args.out),
                )
            ]
            commons.save(args.out / "record.json", data)
            prints = ["explore", *branches(data["runs"]["explore"]["events"])]
            data["panels"].append(
                dict(
                    label="Parallel drafts",
                    ballots=judge(source, prints, data["brief"], "drafts", args.out),
                )
            )
            if "sketch" in trials:
                commons.save(args.out / "record.json", data)
                prints = list(branches(data["runs"]["sketch"]["events"], True))
                task = (
                    data["brief"]
                    + " These are rough color thumbnails. Rank the composition and potential for development. Ignore all unfinished details."
                )
                data["panels"].append(
                    dict(
                        label="First sketches", ballots=judge(source, prints, task, "sketches", args.out)
                    )
                )
        else:
            data["panels"] = [dict(label="Open studio", ballots=judge(source, names, data["brief"]))]
        commons.save(args.out / "record.json", data)
        if args.handoff and not args.extend:
            data["panels"].append(
                dict(
                    label="Same opening",
                    ballots=judge(source, ["1", "handoff"], data["brief"], "handoff"),
                )
            )
            commons.save(args.out / "record.json", data)
    else:
        data = read(source)
        replay(data, args.out, args.projects)
    gallery(data, args.out)
    for panel in data.get("panels", []):
        print(panel["label"], ratings(panel["ballots"]))


if __name__ == "__main__":
    main()
