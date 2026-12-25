"""Host-side orchestration of independent image-flow agents. Standard library only."""

from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess

BIN = Path(__file__).resolve().parents[1] / "build/bin/image_flow"


def cli(*args, data=None):
    run = subprocess.run([BIN, *args], input=json.dumps(data), text=True, capture_output=True)
    if run.returncode:
        raise RuntimeError(run.stderr)
    return run.stdout


def team(project, **request):
    return json.loads(cli("team", "--project", project, "--json", "-", data=request))


def edit(project, author, version, ops):
    return json.loads(
        cli(
            "edit",
            "--project",
            project,
            "--author",
            author,
            "--expect",
            str(version),
            "--ops-json",
            "-",
            data=ops,
        )
    )


def parallel(jobs, worker, concurrency=3):
    with ThreadPoolExecutor(concurrency) as pool:
        return list(pool.map(worker, jobs))


def tile(offer, placement, replace=None):
    """Turn drawing data into operations. Workers never supply operation names or paths."""
    w, h = offer["size"]
    path = replace or "@" + offer["id"]
    if replace:
        ops = [
            dict(action="fill-layer", path=path, rgba=[0, 0, 0, 0]),
            dict(action="resize-layer", path=path, width=w, height=h),
            dict(action="move-node", path=path),
        ]
    else:
        ops = [
            dict(
                action="add-layer",
                id=offer["id"],
                width=w,
                height=h,
                name=offer.get("subject", offer["id"]),
            )
        ]
    ops.append(dict(action="set-layer", path=path, offset=placement["offset"]))
    if "gradient" in offer:
        start, end, y = offer["gradient"]
        ops.append(
            {
                "action": "gradient-layer",
                "path": path,
                "from": start,
                "to": end,
                "from_point": [0, 0],
                "to_point": [0, y],
            }
        )
    shapes = offer["shapes"]
    if not isinstance(shapes, list) or not shapes or len(shapes) > 2048:
        raise ValueError("Expected 1..2048 compact shapes")
    ops.append(dict(path=path, shapes=shapes))
    return ops


def combine(project, offers, *, avoid=(), tasks=None, expect=None):
    """Select a layout once. Publish one version-checked revision per winning author."""
    proposals = {o["id"]: o for o in offers}
    fields = ("id", "size", "author", "positions", "score", "slot", "plane")
    bids = [{k: o[k] for k in fields if k in o} for o in offers]
    request = dict(action="plan", offers=bids, avoid=avoid)
    if expect is not None:
        request["expect"] = expect
    plan = team(project, **request)
    batches = []
    for placement in plan["placements"]:
        o = proposals[placement["id"]]
        replace = tasks[o["id"]]["path"] if tasks is not None else None
        ops = tile(o, placement, replace)
        if not replace and "role" in o:
            ops.append(dict(action="assign", path="@" + o["id"], agent=o["author"], role=o["role"]))
        batches.append(dict(author=o["author"], ops=ops))
    if batches:
        cli(
            "ops",
            "--in",
            project,
            "--check",
            "--ops-json",
            "-",
            data=[op for batch in batches for op in batch["ops"]],
        )
    version = plan["version"]
    for batch in batches:
        version = edit(project, batch["author"], version, batch["ops"])["version"]
    return dict(plan=plan, batches=batches, version=version)


def dispatch(project, workers, *, avoid=(), concurrency=3):
    """Send outstanding tasks to registered owners. Each may decline or return a new tile."""
    state = team(project)
    jobs = [t for t in state["tasks"] if t["agent"] in workers and t["path"] == t["driver"]]
    replies = parallel(jobs, lambda task: workers[task["agent"]](task), concurrency)
    offers, tasks = [], {}
    for i, (task, reply) in enumerate(zip(jobs, replies)):
        if reply is not None:
            key = f"repair{i}"
            tasks[key] = task
            offers.append(
                dict(
                    id=key,
                    author=task["agent"],
                    size=reply["size"],
                    positions=reply["positions"],
                    shapes=reply["shapes"],
                )
            )
    result = (
        combine(project, offers, tasks=tasks, avoid=avoid, expect=state["version"])
        if offers
        else dict(batches=[], version=state["version"])
    )
    result["remaining"] = team(project)["tasks"]
    return result
