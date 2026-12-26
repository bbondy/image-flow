"""Run one independent artist against a shared image-flow project."""

import argparse
import contextlib
import fcntl
import json
import os
from pathlib import Path
import re
import subprocess
import time

from tools.ensemble import edit, team
from tools.garden import garden
from tools.council import lookout
from tools.studio import critique


def write_checkpoint(path, data):
    temporary = path.with_suffix(".tmp")
    with temporary.open("w") as stream:
        json.dump(data, stream, allow_nan=False)
        stream.flush()
        os.fsync(stream.fileno())
    temporary.replace(path)


def assess(view, proposal):
    """A policy may offer alternatives. Prefer fewer violations, then the artist's order."""
    if not isinstance(proposal, dict) or not isinstance(proposal.get("choices", []), list):
        raise ValueError("Expected an object with an optional choices array")
    choices = proposal.get("choices", [])
    memory = proposal.get("memory", view["memory"])
    if len(choices) > 8 or len(json.dumps(memory, allow_nan=False)) > 65536:
        raise ValueError("At most eight choices and 64 KiB of memory")
    return choices, memory


def evaluate(project, view, choices, improve=None, brief=None):
    reviews, best = [], None
    for ops in choices:
        try:
            request = dict(action="preview")
            if brief is not None:
                request = dict(action="counterfactual", path=brief["path"], watch=brief.get("watch", []))
            result = team(project, author=view["author"], expect=view["version"], ops=ops, **request)
        except RuntimeError as error:
            reviews.append(dict(error=str(error).strip()))
            continue
        before = {task["path"]: task for task in result["before"]["tasks"]}
        after = {task["path"]: task for task in result["tasks"]}
        # Never accept new violations, suppress a protection, or worsen a pending task.
        rules = view["document"].get("rules", {})
        safe = all(
            result["rules"].get(path, {}).get("protect") == rule["protect"]
            for path, rule in rules.items()
            if "protect" in rule
        )
        safe &= all(
            path in before and task["visible"] >= before[path]["visible"] for path, task in after.items()
        )
        changed = result["impact"]["changed_pixels"] or result["nodes"] or result["rules"] != rules
        gain = 0
        if improve is not None:
            gain = result["checks"][improve]["visible"] - view["checks"][improve]["visible"]
            safe &= gain > 0 and all(
                result["checks"][key]["visible"] >= check["visible"]
                for key, check in view["checks"].items()
                if "visible" in check
            )
        review = {}
        if brief is not None:
            review = critique(result["comparison"], brief)
            safe &= review["accepted"]
        reviews.append(
            dict(
                critique=review,
                gain=gain,
                impact=result["impact"],
                repairs=result["repairs"],
                tasks=result["tasks"],
                nodes=result["nodes"],
                accepted=bool(safe and changed),
            )
        )
        score = (len(after), -gain, -review.get("score", 0))
        if safe and changed and (best is None or score < best[0]):
            best = (score, len(reviews) - 1)
    return reviews, None if best is None else best[1]


def tick(project, author, policy, checkpoint, options, retries=4):
    state = json.loads(checkpoint.read_text()) if checkpoint.exists() else {}
    for attempt in range(retries):
        view = team(project, action="observe", after=state.get("head", 0), **options)
        if view["reset"]:
            state = {}
        view.update(
            author=author,
            memory=state.get("memory", {}),
            tick=state.get("tick", 0),
            last_review=state.get("last_review", []),
        )
        proposal = policy(view)
        choices, memory = assess(view, proposal)
        reviews, winner = evaluate(project, view, choices, proposal.get("improve"), proposal.get("brief"))
        try:
            if winner is None:
                # A peer may have changed the snapshot while this worker was thinking.
                result = team(project, action="status", expect=view["version"])
            else:
                result = edit(project, author, view["version"], choices[winner])
        except RuntimeError as error:
            if "Stale version" in str(error):
                time.sleep(0.025 * (attempt + 1))
                continue
            raise
        # Preserve the cursor of the input snapshot. The next observation
        # includes our own publication as well as all intervening peer edits.
        write_checkpoint(
            checkpoint,
            dict(
                head=view["head"],
                tick=view["tick"] + 1,
                memory=memory if winner is not None or not choices else view["memory"],
                last_review=reviews,
            ),
        )
        return dict(
            tick=view["tick"],
            head=result["head"],
            winner=winner,
            events=len(view["events"]),
            attempts=attempt + 1,
            reviews=reviews,
        )
    raise RuntimeError("Concurrent writers kept changing the project")


def positive(n):
    value = int(n)
    if value < 1:
        raise argparse.ArgumentTypeError("Expected a positive integer")
    return value


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", required=True, type=Path)
    parser.add_argument("--author", required=True)
    parser.add_argument(
        "--policy", type=Path, help="Trusted executable taking JSON on stdin, default garden"
    )
    parser.add_argument("--lookout", action="store_true", help="Improve at-risk visibility decisions")
    parser.add_argument("--interval", type=positive, default=300, help="Seconds between observations")
    length = parser.add_mutually_exclusive_group()
    length.add_argument("--ticks", type=positive, help="Number of observations, default one")
    length.add_argument("--watch", action="store_true", help="Keep running until interrupted")
    parser.add_argument(
        "--hide", action="append", default=[], help="Ignore a background for space discovery"
    )
    parser.add_argument("--region", type=int, nargs=4)
    args = parser.parse_args()
    if not re.fullmatch(r"[a-zA-Z_][a-zA-Z_0-9-]{0,63}", args.author):
        parser.error("Use an identifier of 1..64 characters as author")
    project = args.project.resolve(strict=True)
    if not project.is_file():
        parser.error("Expected an existing project file")
    options = {"hide": args.hide}
    if args.region:
        options["region"] = args.region
    directory = Path(str(project) + ".history") / "workers"
    directory.mkdir(parents=True, exist_ok=True)
    checkpoint = directory / (args.author + ".json")

    def policy(view):
        if args.lookout:
            return lookout(view)
        if not args.policy:
            return garden(view)
        run = subprocess.run(
            [args.policy.resolve(strict=True)],
            text=True,
            input=json.dumps(view),
            stdout=subprocess.PIPE,
            check=True,
            timeout=120,
        )
        return json.loads(run.stdout)

    with checkpoint.with_suffix(".lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        count = 0
        try:
            while True:
                try:
                    team(
                        project,
                        action="presence",
                        author=args.author,
                        intent="Considering changes" if args.policy or args.lookout else "Tending flowers",
                        ttl=180,
                    )
                    outcome = tick(project, args.author, policy, checkpoint, options)
                    print(json.dumps(outcome), flush=True)
                except (RuntimeError, ValueError, subprocess.SubprocessError, OSError) as error:
                    if not args.watch:
                        raise
                    print(json.dumps(dict(error=str(error))), flush=True)
                finally:
                    with contextlib.suppress(RuntimeError, OSError):
                        team(project, action="presence", author=args.author, intent="")
                count += 1
                if not args.watch and count >= (args.ticks or 1):
                    return
                time.sleep(args.interval)
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
