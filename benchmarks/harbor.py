"""Advance 100 plots by local exchange. Clock and renderers can be restarted independently."""

import argparse
from collections import Counter
import fcntl
import json
from pathlib import Path
import random
import time

from benchmarks.harbor_artists import ROLES
from tools.habitat import write_checkpoint

HERE = Path(__file__).parent / "runs" / "harbor"
DAYS = [
    "Rain collectors",
    "Trading places",
    "The surge",
    "A new crew",
    "Light the harbor",
    "Rebuilding",
    "Lantern night",
]
GOODS = dict(zip(ROLES, ["shelter", "food", "flour", "trade", "light", "water", "culture", "tools"]))


def neighbors(i):
    row = i // 20
    return [row * 20 + (i + step) % 20 for step in (-1, 1)] + [j for j in (i - 20, i + 20) if 0 <= j < 100]


def advance(world, artists, seed):
    hour = world["hour"]
    day = hour // 24 + 1
    plots = world["plots"]
    rng = random.Random(seed + hour)
    if hour in (0, 72):
        # New agents receive the published district plans and stock, no private state.
        for i, plan in enumerate(artists[int(hour > 0)]):
            plots[i] = dict(
                plan,
                agent=f"{'B' if hour else 'A'}{i:02}",
                stock=plots[i].get("stock", 0),
                built=True,
                changes=[],
                received=0,
                initial=plan["use"],
            )
    if hour == 48:
        for p in plots[:40]:
            p.update(built=False, stock=0)
    if hour == 96:
        world["brief"] = "Light the waterfront in amber and indigo. Leave the hills dark."
    order = list(range(100))
    rng.shuffle(order)
    for i in order:
        p = plots[i]
        if not p["built"]:
            continue
        peers = [plots[j] for j in neighbors(i) if plots[j]["built"]]
        p["stock"] = min(12, p["stock"] + 1)
        # Request one surplus unit of a different good from a neighbor.
        for other in peers:
            if other["use"] != p["use"] and other["stock"] > 1:
                other["stock"] -= 1
                p["received"] += 1
                world["exchanges"] += 1
                break
        if day in (1, 3, 4) or (hour + i) % 6 or p["stock"] < 2:
            continue
        counts = Counter(a["use"] for a in peers)
        if not counts[p["use"]]:
            continue
        # One plot at a time sees the latest commitments. Prefer a missing
        # service requested by a neighbor. No global quota or plot assignments.
        available = [role for role in ROLES if not counts[role]]
        needs = [a["priority"] for a in peers]
        if day >= 5 and i < 20:
            needs += ["light"] * 3
        rng.shuffle(available)
        role = max(available, key=lambda u: needs.count(GOODS[u]))
        p["changes"].append(dict(hour=hour, old=p["use"], new=role, neighbors=dict(counts)))
        p.update(use=role, stock=p["stock"] - 2)
    world["hour"] += 1


def run(root, interval, seed, render):
    root.mkdir(parents=True, exist_ok=True)
    with (root / "lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        source = HERE / "artists.json"
        checkpoint = root / "state.json"
        if checkpoint.exists():
            world = json.loads(checkpoint.read_text())
        else:
            world = dict(
                hour=0,
                exchanges=0,
                plots=[{} for _ in range(100)],
                seed=seed,
                artists=json.loads(source.read_text()),
                start=time.time(),
                brief="Grow a seaside civilization.",
            )
            write_checkpoint(checkpoint, world)
        if world["seed"] != seed:
            raise ValueError("Use the checkpoint seed or a new output folder")
        while world["hour"] < 168:
            due = world["start"] + (world["hour"] + 1) * interval
            if interval:
                time.sleep(max(0, due - time.time()))
            advance(world, world["artists"], seed)
            if world["hour"] % 24 == 0:
                day = world["hour"] // 24
                frame = {k: world[k] for k in ("hour", "plots", "exchanges", "brief")}
                write_checkpoint(root / f"day{day}.json", frame)
                print(
                    day,
                    world["exchanges"],
                    Counter(p["use"] for p in world["plots"] if p["built"]),
                    flush=True,
                )
                if render:
                    from benchmarks.harbor_print import publish

                    publish(root, day)
            write_checkpoint(checkpoint, world)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=Path("build/harbor"))
    parser.add_argument("--seed", type=int, default=37)
    clock = parser.add_mutually_exclusive_group()
    clock.add_argument("--hour-seconds", type=float, default=0)
    clock.add_argument("--day-seconds", type=float, help="Seconds between daily renders, e.g. 60")
    parser.add_argument("--render", action="store_true")
    args = parser.parse_args()
    interval = args.hour_seconds if args.day_seconds is None else args.day_seconds / 24
    if not 0 <= interval < float("inf"):
        parser.error("Choose a finite nonnegative interval")
    run(args.out, interval, args.seed, args.render)
