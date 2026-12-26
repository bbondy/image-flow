"""Re-score recorded harbor offers, publish the assignments, and review Cocodona offline."""

from collections import Counter
from contextlib import nullcontext
import json
from pathlib import Path
import random
from statistics import mean
from tempfile import TemporaryDirectory

from benchmarks.harbor_compare import BASE, negotiate
from benchmarks.harbor_artists import ROLES
from benchmarks.switchbacks import saguaro
from tools.ensemble import cli, team, tile
from benchmarks.street import W, H, scenery, building, site
from tools.habitat import tick
from tools.studio import opportunities, propose

OUT = Path("benchmarks/runs/studio")
TARGET = 4


def profile(i, options):
    return dict(specialties=[options[0]], style="Harbor print", preferences=", ".join(options))


def names(i):
    return f"artist{i:02}", f"@plot{i:02}", [f"@plot{(i-1)%30:02}", f"@plot{(i+1)%30:02}"]


def plan(offers, order, project=None):
    # A lightweight board for order sensitivity. Verify the full CLI round
    # produces the same assignments before drawing the street.
    board = dict(profiles={}, supply={}, intentions={}, deliveries={})
    version = 0
    counts = Counter()
    result = [None] * 30
    if project:
        for role in ROLES:
            event = dict(kind="demand", count=TARGET, role=role, why="Keep a mix of port services")
            version = team(project, action="studio", expect=version, author="harbor", event=event)[
                "version"
            ]
    for i in order:
        author, path, neighbors = names(i)
        options = offers[i]["choices"]
        details = profile(i, options)
        board["profiles"][author] = details
        for role in ROLES:
            gap = TARGET - counts[role]
            board["supply"][role] = dict(shortage=max(gap, 0), surplus=max(-gap, 0))
        choice = opportunities(board, author, options, neighbors)[0]["role"]
        if project:
            version = team(
                project,
                action="studio",
                author=author,
                expect=version,
                event=dict(kind="profile", **details),
            )["version"]
            bid = propose(
                project,
                author,
                path,
                options,
                "Meet demand without repeating the neighbors",
                neighbors=neighbors,
                expect=version,
                publish=True,
            )
            version = bid["version"]
            assert choice == bid["intent"]["role"]
        board["intentions"][path] = dict(role=choice)
        result[i] = choice
        counts[choice] += 1
    return result


def score(street):
    return dict(
        services=len(set(street)),
        largest=max(Counter(street).values()),
        adjacent=sum(a == b for a, b in zip(street, street[1:] + street[:1])),
    )


def measure():
    source = json.loads((BASE / "choices.json").read_text())
    streets = {"solo": source["solo"]}
    trials = {}
    for key in ("blind", "review"):
        offers = source[key]
        streets[key] = [o["choices"][0] for o in offers]
        streets[key + "_studio"] = plan(offers, range(30))
        streets[key + "_negotiated"] = negotiate(offers)[0]
        runs = [score(plan(offers, random.Random(seed).sample(range(30), 30))) for seed in range(100)]
        trials[key] = dict(available=sorted({role for o in offers for role in o["choices"]}))
        for field in runs[0]:
            values = [r[field] for r in runs]
            trials[key][field] = dict(min=min(values), mean=mean(values), max=max(values))
    return dict(streets=streets, scores={k: score(v) for k, v in streets.items()}, orders=trials)


def desert(root):
    project = root / "cactus.iflow"
    start = json.loads(Path("samples/cocodona.json").read_text())
    cli("ops", "--width", "1440", "--height", "900", "--ops-json", "-", "--out", project, data=start)
    policy = dict(
        brief=dict(path="@west", watch=["@trail", "@flag"]),
        choices=[saguaro("west", x, y) for x, y in [(210, 526), (377, 612), (5, 430), (1130, 434)]],
    )
    outcome = tick(project, "west", lambda view: policy, root / "artist.json", {})
    for i, ops in enumerate(policy["choices"]):
        target = root / "first.png" if i == 0 else OUT / f"choice{i}.png"
        cli(
            "ops",
            "--width",
            "1440",
            "--height",
            "900",
            "--ops-json",
            "-",
            "--render",
            target,
            data=start + ops,
        )
    if (root / "first.png").read_bytes() != (OUT.parent / "switchbacks" / "west.png").read_bytes():
        raise ValueError("First render differs from the original cactus proposal")
    assert outcome["winner"] is not None
    cli("render", "--in", project, "--out", root / "winner.png")
    chosen = OUT / f"choice{outcome['winner']}.png" if outcome["winner"] else root / "first.png"
    assert (root / "winner.png").read_bytes() == chosen.read_bytes()
    return dict(winner=outcome["winner"], reviews=[r["critique"] for r in outcome["reviews"]])


def render(root, result):
    recorded = json.loads((BASE / "choices.json").read_text())
    background = scenery()
    for name, street in result["streets"].items():
        p = root / (name + ".iflow")
        cli("new", "--width", str(W), "--height", str(H), "--out", p)
        if name.endswith("_studio"):
            committed = plan(recorded[name.split("_")[0]], range(30), p)
            if committed != street:
                raise RuntimeError("Studio output differs from replay")
        parts = [dict(author="printmaker", why="Hold scenery constant", ops=background)]
        for i, role in enumerate(street):
            author, path, _ = names(i)
            blueprint = dict(
                use=role,
                paint="ivory",
                height=2 + i % 3,
                roof="gable",
                motif="stripe",
                changes=True,
                built=True,
                received=0,
            )
            x, y = site(i)
            offer = dict(id=path[1:], size=[66, 150], subject=role, shapes=building(i, blueprint, 5))
            parts.append(dict(author=author, why=role, ops=tile(offer, dict(offset=[x - 32, y - 144]))))
        version = team(p)["version"]
        response = team(p, action="merge", analyze=False, parts=parts, apply=True, expect=version)
        if not response["applied"]:
            raise RuntimeError(response["error"])
        if name.endswith("_studio"):
            published = team(p, action="studio")["studio"]
            assert not published["intentions"]
            assert sum(n["visible"] for n in published["supply"].values()) == 30
        cli("render", "--in", p, "--out", OUT / (name + ".png"))
        print(name, flush=True)


def publish(name, data):
    (OUT / (name + ".js")).write_text("const " + name + " = " + json.dumps(data, indent=2) + ";\n")


if __name__ == "__main__":
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cactus", action="store_true")
    parser.add_argument("--projects", type=Path, help="Keep layered sessions in a new folder")
    args = parser.parse_args()
    OUT.mkdir(exist_ok=True, parents=True)
    if args.projects:
        args.projects.mkdir(parents=True, exist_ok=False)
    with nullcontext(args.projects) if args.projects else TemporaryDirectory() as tmp:
        if args.cactus:
            data = desert(Path(tmp))
            publish("cactus", data)
        else:
            result = measure()
            print(result["scores"], result["orders"], flush=True)

            render(Path(tmp), result)
            publish("streets", result)
