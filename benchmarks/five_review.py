"""Audit the 5+5 drawing record, replay it in Image Flow and export a blind gallery."""

import argparse
import base64
import json
from pathlib import Path
import random
import shutil

from benchmarks import commons, five
from benchmarks.atelier import compact, render
from tools.ensemble import cli
from tools.workspace import Client


def read(path):
    return json.loads(path.read_text())


def audit_live(root, data):
    """Check the public record against private CLI sessions without exporting their IDs."""
    sessions = {}
    prior = {}
    for stage, row in enumerate(data["rounds"], 1):
        plan = row["plan"]
        directions = list(plan["directions"])

        def verify(role, usage, suffix=""):
            source = read(root / "private" / f"five-{stage}-{role}{suffix}.json")
            if sessions.setdefault(role, source["thread"]) != source["thread"]:
                raise ValueError("Session changed during run")
            if any(source["usage"][k] - prior.get(role, {}).get(k, 0) != v for k, v in usage.items()):
                raise ValueError("Usage differs from session")
            prior[role] = source["usage"]
            return source

        director = verify("director", row["usage"])["response"]
        random.Random(816 + stage).shuffle(director["directions"])
        if director != plan:
            raise ValueError("Coordinator plan changed")
        for i, p in enumerate(row["proposals"], 1):
            role = f"painter{i}"
            attempt = p.get("attempts", 1) - 1
            path = root / "private" / f"five-{stage}-{role}.json"
            initial = read(path if path.exists() else path.with_suffix(".meta"))
            response = verify(role, p["usage"], f"-retry{attempt}" if attempt else "")
            if initial["thread"] != response["thread"]:
                raise ValueError("Retry changed artist")
            if response["response"] != p["response"] or directions[i - 1] not in initial["prompt"]:
                raise ValueError("Artist assignment or edit changed")
        for i, b in enumerate(row["ballots"], 1):
            answer = verify(f"juror{i}", b["usage"])["response"]
            if [b["order"][j - 1] for j in answer["rank"]] != b["rank"] or answer["reason"] != b[
                "reason"
            ]:
                raise ValueError("Ballot changed")
    if len(set(sessions.values())) != 11:
        raise ValueError("Expected eleven separate sessions")


def validate(stage, row):
    for k in ("ballots", "proposals"):
        if [e["id"] for e in row[k]] != list(five.FIVE):
            raise ValueError("Require one response per role")
    if (
        len({d.strip().casefold() for d in row["plan"]["directions"] if d.strip()}) != 5
        or len(row["plan"]["directions"]) != 5
    ):
        raise ValueError("Expected five separate directions")
    if five.tally(row["ballots"], stage) != row["score"]:
        raise ValueError("Invalid result")
    if row["name"] != five.STEPS[stage - 1][0]:
        raise ValueError("Round changed")


def publish(path, stage, row, canvas, *, proposal_ops=None):
    """Use the real proposal, jury, vote and publish protocol. No direct edits."""
    director = Client(path, "coordinator")
    version = director.call("board")["version"]
    key = f"round-{stage}"

    def post(author, kind, **fields):
        nonlocal version
        result = Client(path, author).call(kind, expect=version, **fields)
        version = result["version"]
        return result

    post("coordinator", "comment", thread=key, body=row["plan"]["keep"])
    ids = {i: f"{key}-draft-{i}" for i in five.FIVE}
    for p, why in zip(row["proposals"], row["plan"]["directions"]):
        ops = proposal_ops(p) if proposal_ops else commons.operations(canvas, p)[1]
        i = p["id"]
        post(f"painter{i}", "propose", id=ids[i], why=why, ops=ops)
    order = [ids[i] for i in five.orders(stage + 100)[0]]
    post("coordinator", "jury", id=key, ids=order, voters=[f"juror{i}" for i in five.FIVE])
    for vote in row["ballots"]:
        post(
            f"juror{vote['id']}", "vote", id=key, rank=[ids[i] for i in vote["rank"]], why=vote["reason"]
        )
    jury = director.call("board")["workspace"]["juries"][key]
    if jury["winner"] != ids[row["score"]["winner"]]:
        raise ValueError("Native winner differs")
    for i in five.FIVE:
        score = jury["scores"][ids[i]]
        if (score["votes"], score["rank_sum"]) != (
            row["score"]["votes"][i - 1],
            row["score"]["rank_sums"][i - 1],
        ):
            raise ValueError("Native score differs")
    if not post("coordinator", "publish", ids=[jury["winner"]])["applied"]:
        raise ValueError("Publication failed")


def replay(data, out, project=False, source=None):
    if len(data["rounds"]) != len(five.STEPS):
        raise ValueError("Missing rounds")
    out.mkdir(parents=True)
    path = out / "studio.iflow"
    if project:
        cli("new", "--width", "1200", "--height", "800", "--out", path)
    canvas = {}
    previous = None
    panels = []
    for stage, row in enumerate(data["rounds"], 1):
        validate(stage, row)
        choices = []
        for p, direction in zip(row["proposals"], row["plan"]["directions"]):
            branch = canvas.copy()
            changed = commons.accept(branch, canvas, p["response"])
            if not changed or changed != p["changed"]:
                raise ValueError("Edit changed")
            option = out / f"{stage}-{p['id']}.png"
            render(commons.layers(branch), option)
            png = option.read_bytes()
            if source and png != (source / f"round-{stage}" / f"{p['id']}.png").read_bytes():
                raise ValueError("Replay differs from voted preview")
            choices.append(dict(id=p["id"], direction=direction, png=base64.b64encode(png).decode()))
        if len({c["png"] for c in choices} | {previous}) != 6:
            raise ValueError("Repeated option")
        winner = row["score"]["winner"]
        if project:
            publish(path, stage, row, canvas)
            cli("render", "--in", path, "--out", out / "proof.png")
            if (out / "proof.png").read_bytes() != (out / f"{stage}-{winner}.png").read_bytes():
                raise ValueError("Editable project differs from voted winner")
            (out / "proof.png").unlink()
        previous = choices[winner - 1]["png"]
        canvas = commons.change(canvas, row["proposals"][winner - 1]["response"])
        panels.append(
            dict(
                name=row["name"],
                keep=row["plan"]["keep"],
                choices=choices,
                ballots=row["ballots"],
                score=row["score"],
            )
        )
        print(stage, row["name"], row["score"], flush=True)
    shutil.copyfile(out / f"{stage}-{winner}.png", out / "final.png")
    return panels


def replay_solo(source, team, out, project=False):
    """Replay the artist's own edits without exposing private session identifiers."""
    root = source if source.is_dir() else None
    solo = read(root / "solo.json" if root else source)
    if solo["brief"] != team["brief"]:
        raise ValueError("The two prints must have the same brief")
    if [r["name"] for r in solo["rounds"]] != [r["name"] for r in team["rounds"]]:
        raise ValueError("Mismatched solo stages")
    canvas, previous = {}, None
    previews = []
    for stage, row in enumerate(solo["rounds"], 1):
        if root:
            attempt = row.get("attempts", 1) - 1
            suffix = f"-retry{attempt}" if attempt else ""
            reply = read(root / "private" / f"solo-print-{stage}{suffix}.json")
            if previous and reply["thread"] != previous["thread"]:
                raise ValueError("Solo session changed")
            before = previous["usage"] if previous else {}
            if any(reply["usage"][k] - before.get(k, 0) != v for k, v in row["usage"].items()):
                raise ValueError("Solo usage changed")
            if reply["response"] != row["response"] or solo["brief"] not in reply["prompt"]:
                raise ValueError("Solo response or brief changed")
            previous = reply
        edits = commons.accept(canvas, canvas.copy(), row["response"])
        if not edits or edits != row["changed"]:
            raise ValueError("Solo drawing changed")
        path = out / f"solo-{stage}.png"
        render(commons.layers(canvas), path)
        png = path.read_bytes()
        if root and (root / path.name).read_bytes() != png:
            raise ValueError("Solo replay differs from original")
        previews.append(dict(png=base64.b64encode(png).decode()))
    if project:
        commons.project(out / "solo.iflow", [dict(r, id=0) for r in solo["rounds"]])
        if (out / "solo.png").read_bytes() != png:
            raise ValueError("Solo project differs from final print")
    else:
        shutil.copyfile(path, out / "solo.png")
    commons.save(out / "solo.json", solo)
    return dict(
        previews=previews,
        soloTokens=sum(r["usage"]["output_tokens"] for r in solo["rounds"]),
        teamTokens=sum(
            entry["usage"]["output_tokens"]
            for r in team["rounds"]
            for entry in [r, *r["proposals"], *r["ballots"]]
        ),
    )


def gallery(data, panels, out, solo=None):
    document = Path(__file__).with_name("five_review.html").read_text()
    payload = dict(brief=data["brief"].split("1200 by 800")[0].strip(), panels=panels, solo=solo)
    (out / "index.html").write_text(
        document.replace("/*DATA*/", compact(payload).replace("<", "\\u003c"))
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="Live run directory or public record.json")
    parser.add_argument("out", type=Path)
    parser.add_argument("--project", action="store_true")
    parser.add_argument(
        "--solo", type=Path, help="Live solo directory or published solo.json for comparison"
    )
    args = parser.parse_args()
    root = args.source if args.source.is_dir() else None
    data = read(root / "record.json" if root else args.source)
    if root:
        audit_live(root, data)
    panels = replay(data, args.out, args.project, root)
    solo = replay_solo(args.solo, data, args.out, args.project) if args.solo else None
    gallery(data, panels, args.out, solo)
    commons.save(args.out / "record.json", data)
