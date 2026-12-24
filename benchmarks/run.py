"""Score one model wrapper, a directory of saved JSON answers, or the reference answers."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import time

ROOT = Path(__file__).resolve().parents[1]
BIN = ROOT / "build/bin/image_flow"
REFERENCE = ROOT / "benchmarks/reference"
TASKS = {
    "badge": "On @badge draw a filled circle centered at (48,48), radius 32, RGB 16,120,152. Add an opaque white plus using rectangles (44,28,8,40) and (28,44,40,8).",
    "walls": "On @walls draw a solid RGB 220,182,130 rectangle (16,40,64,48) and a door (40,60,16,28) in RGB 44,50,70.",
    "roof": "Leave @walls untouched. On a new @roof layer draw a filled RGB 188,60,45 triangular roof. Its base extends 8 pixels beyond each side at the top of the walls. Its apex is centered 32 pixels above the base."
}
ALLOWED = {"add-layer", "draw-fill-circle", "draw-fill-rect", "draw-fill-polygon", "draw-path", "draw-line"}


def cli(*args, data=None):
    result = subprocess.run([BIN, *args], input=data, text=True, capture_output=True, timeout=20)
    if result.returncode:
        raise ValueError(result.stderr.strip())
    return result.stdout


def evaluate(args, folder):
    schema = json.loads(cli("help", "ops", "--json"))
    scores = {}
    for name, prompt in TASKS.items():
        scene = "house" if name in ("walls", "roof") else name
        ref = folder / (scene + "-target.iflow")
        project = folder / (scene + ".iflow")
        if name != "roof":
            for path in (ref, project):
                cli("new", "--width", "96", "--height", "96", "--out", path)
        cli("edit", "--project", ref, "--ops-json", REFERENCE / (name + ".json"))
        task = {"task": name, "prompt": prompt, "instructions":
                "Return only an array of JSON operations. Start with add-layer and only the specified id (without @). Draw only on this layer. Maximum 64 operations. Rectangles are x,y,width,height. Use opaque RGBA. Origin is top left.",
                "operations": {k: schema[k] for k in sorted(ALLOWED)},
                "document": json.loads(cli("info", "--in", project, "--json"))}
        if name == "roof":
            task["previous"] = json.loads(cli("history", "--project", project))["revisions"][-1]["ops"]
            task["bounds"] = json.loads(cli("inspect", "--in", project))["bounds"]
        start = time.monotonic()
        row = scores[name] = {"score": 0}
        try:
            if args.agent:
                answer = subprocess.run(args.agent, input=json.dumps(task), text=True, capture_output=True,
                                        timeout=args.timeout, check=True).stdout
            else:
                answer = ((args.answers or REFERENCE) / (name + ".json")).read_text()
            ops = json.loads(answer)
            if not isinstance(ops, list) or not 1 <= len(ops) <= 64:
                raise ValueError("Expected 1..64 operations")
            for i, op in enumerate(ops):
                if not isinstance(op, dict) or op.get("action") not in ALLOWED:
                    raise ValueError("Unsupported benchmark operation")
                if i == 0:
                    if op != {"action": "add-layer", "id": name}:
                        raise ValueError("Start with add-layer and the requested id only")
                elif op.get("path") != "@" + name:
                    raise ValueError("Each role can draw only on its own layer")
            cli("edit", "--project", project, "--ops-json", "-", data=json.dumps(ops))
            # Compare the full accumulated scene and require the correct node to exist.
            cli("inspect", "--in", project, "--path", "@" + name)
            diff = json.loads(cli("inspect", "--in", project, "--against", ref))
            row.update(score=round(diff["similarity"], 6), changed_pixels=diff["changed_pixels"], ops=len(ops))
        except (ValueError, TypeError, OSError, subprocess.SubprocessError) as error:
            row["error"] = str(error)
        row["seconds"] = round(time.monotonic() - start, 3)
    return scores


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--answers", type=Path)
    group.add_argument("--agent", nargs="+", help="command taking a task on stdin and printing JSON ops")
    parser.add_argument("--timeout", type=int, default=120)
    parser.add_argument("--label", default="run")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        scores = evaluate(args, Path(tmp))
    print(json.dumps({"label": args.label, "tasks": scores,
                      "mean": round(sum(v["score"] for v in scores.values()) / len(scores), 6)}, indent=2))
    if not args.answers and not args.agent and any(v["score"] != 1 for v in scores.values()):
        raise SystemExit(1)


if __name__ == "__main__":
    main()
