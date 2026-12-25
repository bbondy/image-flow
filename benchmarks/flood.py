"""Run a shared village drawing session or replay recorded decisions offline."""

from tools.ensemble import cli, combine, dispatch, edit, parallel, tile
import json
from pathlib import Path
import subprocess
import time

ROOT = Path(__file__).resolve().parents[1]
REPLIES = None
WORK = ROOT / "build/flood"
GOAL = "Build a beautiful, thriving village together."
FORMAT = """Choose your own subject, responsibility, size and three possible positions on a 720x440 blank-at-start canvas. You own one transparent rectangular tile. Think about how the other artists can use your contribution. Use the 'back' plane only for large scenery behind existing art, otherwise 'front'. Make a handsome detailed midcentury travel poster illustration. Use harmonious deep indigo shadows, sea green, sunlit cream, vermilion, gold and apricot. No letters. Share your intended relationship in a short note.
Return only a JSON object {"subject":"short name","role":"your responsibility","plane":"front","size":[w,h],"positions":[[x,y],[x,y],[x,y]],"note":"...","shapes":[...]}. Positions are top left in global coordinates, fully on canvas, best first. Shapes in LOCAL pixel coordinates (0,0) upper left of tile, y down, stay inside. Use 12 to 28 layered, filled shapes. Only these arrays: ["rect",C,x,y,width,height], ["poly",C,[[x,y],[x,y],[x,y],...]], ["circle",C,cx,cy,radius], ["ellipse",C,cx,cy,rx,ry], ["line",C,x0,y0,x1,y1]. Replace C with [r,g,b] or [r,g,b,a] bytes. Integers only. No code, tools or markdown."""


def ask(job):
    key, prompt = job
    path = WORK / (key + ".json")
    if REPLIES is not None:
        # Never fall through to a model call during offline playback.
        record = dict(REPLIES[key], key=key)
        path.write_text(json.dumps(record))
        return record
    if path.exists():
        record = json.loads(path.read_text())
        if record.get("prompt") == prompt:
            return record
    answer = WORK / (key + ".answer")
    args = [
        "codex",
        "exec",
        "--ephemeral",
        "--ignore-user-config",
        "--no-read-memories",
        "--no-subagents",
        "--web-search",
        "disabled",
        "--sandbox",
        "read-only",
        "--skip-git-repo-check",
        "--effort",
        "low",
        "--json",
        "-o",
        str(answer),
        "-",
    ]
    start = time.time()
    process = subprocess.run(
        args, cwd=WORK / "empty", text=True, capture_output=True, input=prompt, timeout=180, check=True
    )
    events = [json.loads(line) for line in process.stdout.splitlines() if line.startswith("{")]
    usage = next(e["usage"] for e in events if e["type"] == "turn.completed")
    data = answer.read_text().strip().removeprefix("```json").removesuffix("```")
    record = dict(
        key=key,
        prompt=prompt,
        response=json.loads(data),
        usage=usage,
        seconds=round(time.time() - start, 2),
    )
    path.write_text(json.dumps(record, ensure_ascii=False))
    print(key, record["seconds"], record["response"].get("subject"), flush=True)
    return record


def wave(first, scene):
    jobs = [
        (f"artist{i:02}", f"{GOAL}\nYou are artist {i} of 30.\n{FORMAT}\nShared state: {scene}")
        for i in range(first, first + 3)
    ]
    return parallel(jobs, ask)


def describe(scene):
    return json.dumps(scene, ensure_ascii=False, separators=(",", ":")) if scene else "Empty."


def offer(record):
    r = record["response"]
    w, h = r["size"]
    positions = [[max(0, min(720 - w, x)), max(0, min(440 - h, y))] for x, y in r["positions"]]
    return dict(
        id=record["key"],
        author=record["key"][:8],
        slot=r["subject"].strip().lower(),
        size=[w, h],
        positions=positions,
        plane=r["plane"],
    )


def round_of_artists(first, scene, project):
    records = wave(first, describe(scene))
    accepted = []
    for attempt in range(4):
        offers = [offer(r) for r in records]
        result = json.loads(
            cli("team", "--project", project, "--json", "-", data=dict(action="plan", offers=offers))
        )
        pending = []
        for p in result["placements"]:
            record = next(r for r in records if r["key"] == p["id"])
            r = record["response"]
            scene.append(
                dict(
                    id=p["id"][:8],
                    subject=r["subject"],
                    plane=r["plane"],
                    box=p["offset"] + r["size"],
                    note=r["note"],
                )
            )
            accepted.append(dict(key=p["id"], offset=p["offset"], rank=p["rank"]))
        print(
            "Round",
            first // 3 + 1,
            "accepted",
            len(result["placements"]),
            "retry",
            result["rejected"],
            flush=True,
        )
        if not result["rejected"]:
            return accepted
        for key in result["rejected"]:
            agent = key[:8]
            prompt = (
                f"{GOAL}\nYou are {agent}. Your previous offer conflicted with another artist. "
                f"Propose a different subject, vary the scale.\n{FORMAT}\nShared state: {describe(scene)}"
            )
            pending.append((agent + "retry" + str(attempt), prompt))
        records = parallel(pending, ask)
    raise RuntimeError("Unresolved offers")


def collect():
    (WORK / "empty").mkdir(parents=True, exist_ok=True)
    project = WORK / "layout.iflow"
    if not project.exists():
        cli("new", "--width", "720", "--height", "440", "--out", project)
    scene, accepted = [], []
    for i in range(1, 31, 3):
        if i == 16:
            scene.append(
                dict(
                    event="FLOOD! Opaque water covers everything from y=218 down to bottom. Respond to this disaster. Your new artwork goes above water."
                )
            )
        accepted.extend(round_of_artists(i, scene, project))
        (WORK / "plan.json").write_text(json.dumps(dict(scene=scene, accepted=accepted), indent=2))


def variations():
    styles = [
        "Alpine sunrise",
        "Italian riviera",
        "Tuscan evening",
        "Balkan hills",
        "Festival morning",
        "Swiss lakeside",
        "Pacific northwest",
        "Kyoto twilight",
        "Sunny Andalucia",
        "Provençal noon",
    ]
    jobs = []
    for i, style in enumerate(styles, 1):
        prompt = f"""Redesign the environment of this original 720x440 illustrated village poster. Theme {style}. It has transparent gaps. Make a sumptuous, very detailed midcentury silkscreen travel poster of a beautiful thriving village. No letters. Two separate interchangeable planes spanning the full canvas. First sky with sun, layered distant mountains, clouds, sweeping wings of birds, luminous atmosphere. Then terrain: start at y=185 +/- 30, cover all the lower canvas to bottom completely. Rolling hills, a lively rhythm of little homes, cypresses and winding paths around a warm cobbled plaza. Existing other artists' objects will overlay both planes afterwards: central bell tower from y=109 to 266, bakeries left and right, windmill far right and dancers on the plaza at y=380. Don't redraw those. Palette indigo shadows, sea green, sunlit cream, vermilion, gold and apricot.
Return only JSON {{"subject":"short title","top":[r,g,b],"horizon":[r,g,b],"sky":[...],"terrain":[...]}}. Sky gradient from top to horizon y=200 applied by host before your shapes. Give 12-20 sky shapes and 25-40 terrain shapes. Coordinates absolute pixels, y down. Only these arrays:{FORMAT.split('Only these arrays:')[1]}"""
        if i >= 6:
            prompt = prompt.replace(
                "12-20 sky shapes and 25-40 terrain shapes.",
                "12 sky shapes and 28 terrain shapes. Maximum 7 vertices per polygon. Keep response under 1800 tokens.",
            )
        jobs.append((f"variant{i:02}", prompt))
    parallel(jobs, ask)


def read(key):
    return json.loads((WORK / (key + ".json")).read_text())


def water():
    import random

    rng = random.Random(418)
    waves = []
    for i in range(102):
        x, y = rng.randrange(720), rng.randrange(258)
        length = rng.randrange(4, 62)
        color = rng.choice([[255, 238, 191, 155], [135, 226, 210, 145], [40, 80, 118, 118]])
        waves.append(["poly", color, [[x, y], [x + length, y - 1], [x + length // 2, y + 2]]])
    return [
        dict(action="add-layer", id="flood", height=260),
        dict(action="set-layer", path="@flood", offset=[0, 218]),
        {
            "action": "gradient-layer",
            "path": "@flood",
            "from": [66, 183, 179],
            "to": [27, 67, 109],
            "from_point": [0, 0],
            "to_point": [0, 220],
        },
        dict(action="add-layer", id="foam", height=260),
        dict(action="set-layer", path="@foam", offset=[0, 218]),
        dict(path="@foam", shapes=waves),
        dict(action="link", path="@foam", source="@flood"),
    ]


def normalize(shapes):
    # Two malformed tuples in the recorded run. Preserve original replies on disk.
    for s in shapes:
        if s[0] == "poly" and len(s) == 4 and s[3] == [[0, 0]]:
            s.pop()
        if s[0] == "ellipse" and len(s) == 5 and isinstance(s[2], list):
            s[2:3] = s[2]
    return shapes


def drawing():
    batches = []
    for index, placement in enumerate(read("plan")["accepted"]):
        if index == 15:
            batches.append(dict(author="weather", ops=water()))
        key = placement["key"]
        author = key[:8]
        r = read(key)["response"]
        path = "@" + author
        normalize(r["shapes"])
        ops = tile(dict(r, id=author), placement)
        if r["plane"] == "back":
            ops.append(dict(action="move-node", path=path, index=0))
        ops.append(dict(action="assign", path=path, agent=author, role=r["role"]))
        if index < 15:
            ops.append(dict(action="protect", path=path, minimum=0.25, mode="report"))
        batches.append(dict(author=author, ops=ops))
    return batches


def preview():
    batches = drawing()
    for name, n in [("before", 15), ("event", 16), ("after", 31)]:
        cli(
            "ops",
            "--width",
            "720",
            "--height",
            "440",
            "--render",
            WORK / (name + ".png"),
            "--ops-json",
            "-",
            data=[op for batch in batches[:n] for op in batch["ops"]],
        )


def respond(project):
    scene = read("plan")["scene"]
    layers = {item["id"]: item for item in scene if "id" in item}
    rescuers = list(layers.values())[15:]
    # Find open water with room for a small tile, leaving a gap between candidates.
    openings = [
        [x, y]
        for y in range(224, 411, 36)
        for x in range(3, 670, 56)
        if all(
            x + 50 <= a or x >= a + w or y + 30 <= b or y >= b + h
            for a, b, w, h in (r["box"] for r in rescuers)
        )
    ]

    def worker(task):
        agent = task["agent"]
        prompt = f"""You are {agent}, responsible for {task['role']}. Your contribution was {layers[agent]['subject']}. A flood covered it. Fewer than 25% of your pixels remain. Redesign your own object to adapt or be rescued, in a little floating vignette. Keep it recognizable. You may add a tiny raft or waterlines. Sea-green floodwater behind. Bright apricot, vermilion, gold, cream, deep indigo shadows, midcentury travel poster. Your new transparent tile is 50x30 pixels. Give three preferred top-left positions from these safe openings {openings}. No letters. Use 8 to 15 shapes in LOCAL coordinates x=0..49 y=0..29, y down.
Should your drawing follow future water-level changes? Include "float" as a boolean. Return only JSON {{"subject":"short title","float":true,"size":[50,30],"positions":[[x,y],[x,y],[x,y]],"shapes":[...]}}. Only these arrays:{FORMAT.split('Only these arrays:')[1]}"""
        reply = ask(("response" + agent[-2:], prompt))["response"]
        if reply["size"] != [50, 30] or any(p not in openings for p in reply["positions"]):
            raise ValueError("Unexpected repair placement")
        # Let each caller use the remaining safe locations as fallback positions.
        extra = [p for p in openings if p not in reply["positions"]]
        reply["positions"] = (reply["positions"] + extra)[:16]
        normalize(reply["shapes"])
        return reply

    return dispatch(project, {k: worker for k in layers}, avoid=["@" + r["id"] for r in rescuers])


def designs(scores):
    for i, (sky, terrain) in enumerate(scores, 1):
        agent = f"variant{i:02}"
        r = read(agent)["response"]
        for plane, score in [("sky", sky), ("terrain", terrain)]:
            o = dict(
                id=agent + plane,
                author=agent,
                slot=plane,
                plane=plane,
                score=score,
                subject=r["subject"] + " / " + plane,
                size=[720, 440],
                positions=[[0, 0]],
                role=plane,
                shapes=normalize(r[plane]),
            )
            if plane == "sky":
                o["gradient"] = [r["top"], r["horizon"], 200]
            yield o


def show_variants():
    layers = [op for batch in drawing()[:15] for op in batch["ops"]]
    choices = iter(designs([(0, 0)] * 10))
    for i in range(1, 11):
        ops = [op for o in [next(choices), next(choices)] for op in tile(o, dict(offset=[0, 0]))]
        cli(
            "ops",
            "--width",
            "720",
            "--height",
            "440",
            "--render",
            WORK / f"v{i}.png",
            "--ops-json",
            "-",
            data=ops + layers,
        )


def render(project, name):
    cli("render", "--in", project, "--out", WORK / (name + ".png"))


def publish(scores):
    project = WORK / "village.iflow"
    if project.exists():
        raise FileExistsError("Choose a fresh --out directory for the project")
    cli("new", "--width", "720", "--height", "440", "--out", project)
    selection = combine(project, list(designs(scores)))
    batches = selection["batches"]
    print("Selected", selection["plan"]["placements"], flush=True)
    for i, batch in enumerate(drawing(), 1):
        result = edit(project, batch["author"], len(batches), batch["ops"])
        batches.append(batch)
        if i in (15, 16, 31):
            render(project, {15: "village", 16: "flood", 31: "rescue"}[i])
    jobs = result["tasks"]
    print("Tasks:", len(jobs), flush=True)
    fixes = respond(project)
    batches.extend(fixes["batches"])
    links = []
    for batch in fixes["batches"]:
        agent = batch["author"]
        if read("response" + agent[-2:])["response"].get("float") is True:
            links.append(dict(action="link", path="@" + agent, source="@flood", factor=[0, 1]))
    if links:
        edit(project, "weather", len(batches), links)
    render(project, "rebuilt")
    cli("ops", "--in", project, "--op", "set-layer path=@flood offset=0,190", "--render", WORK / "rise.png")
    report = dict(
        choices=selection["plan"],
        tasks=jobs,
        repairs=fixes.get("plan"),
        remaining=fixes["remaining"],
        links=links,
    )
    (WORK / "report.json").write_text(json.dumps(report, indent=2))
    print("Remaining:", len(fixes["remaining"]), "floating:", len(links), flush=True)
    script = []
    for i, b in enumerate(batches, 1):
        script.extend(b["ops"])
        if i >= 2:
            delay = {17: 180, 18: 110, 33: 140, len(batches): 230}.get(i, 23)
            script.append(dict(action="frame", delay_cs=delay))
    script.extend(links)
    script.append(
        dict(action="keyframe", path="@flood", translate=[0, -28], frames=12, ease="in-out", delay_cs=8)
    )
    script.append(dict(action="frame", delay_cs=150))
    cli(
        "ops",
        "--width",
        "720",
        "--height",
        "440",
        "--animate",
        WORK / "village.gif",
        "--ops-json",
        "-",
        data=script,
    )


def main():
    global WORK, REPLIES
    import argparse

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build/flood-replay")
    parser.add_argument(
        "--live", action="store_true", help="Request new drawings using Codex CLI (uses model quota)"
    )
    args = parser.parse_args()
    WORK = args.out.resolve()
    if (WORK / "village.iflow").exists():
        parser.error("Choose a fresh --out directory")
    archive = json.loads((Path(__file__).parent / "runs/flood/records.json").read_text())
    if not args.live:
        REPLIES = archive["replies"]
    collect()
    preview()
    variations()
    show_variants()
    # The archived art-direction scores apply only to the recorded submissions.
    publish([(0, 0)] * 10 if args.live else archive["scores"])
    print(WORK)


if __name__ == "__main__":
    main()
