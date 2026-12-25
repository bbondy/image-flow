"""Run the same geometry tasks through three drawing interfaces, or rescore a recorded run."""
import argparse
import ast
import json
from pathlib import Path
import re
import tempfile
import time
from urllib.request import ProxyHandler, Request, build_opener
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw

from run import cli, TASKS

FORMATS = {
    "iflow": """Return a JSON array. Start with {"action":"add-layer","id":"NAME"}.
Then use {"action":"draw-fill-rect","path":"@NAME","x":1,"y":2,"width":3,"height":4,"rgba":[1,2,3,255]},
draw-fill-circle with cx,cy,radius or draw-fill-polygon with points:[[x,y],...] instead of x,y,width,height.
All drawing operations require path and rgba.""",
    "svg": """Return one SVG with width="96" height="96". Use only filled rect, circle or polygon
elements directly inside svg, with explicit coordinates and hexadecimal #rrggbb fills.""",
    "python": """Return only Python Pillow calls on an existing ImageDraw object named draw.
Use draw.rectangle([left,top,right,bottom], fill=(r,g,b)), draw.ellipse with the same signature
or draw.polygon([(x,y),...], fill=(r,g,b)). Literal integers only. No imports or variables.
Bounding boxes include both endpoints.""",
}


def prompt(task, fmt):
    context = "Existing walls occupy (16,40,64,48). Return the roof alone on transparent pixels. " if task == "roof" else ""
    return ("Draw on a transparent 96x96 canvas. Top-left origin. Rectangles in the task use x,y,width,height. "
            "Opaque colors. Return raw code only, no explanation or Markdown. " + context + TASKS[task]
            + "\n" + FORMATS[fmt].replace("NAME", task))


def generate(model, folder):
    host = "http://127.0.0.1:11434/api/"
    # Do not forward local inference requests through an environment proxy.
    urlopen = build_opener(ProxyHandler({})).open
    with urlopen(host + "tags", timeout=10) as response:
        local = next((m for m in json.load(response)["models"] if m["name"] == model), None)
    if not local or local.get("remote_host") or "cloud" in model or local["size"] < 1_000_000:
        raise ValueError("Specify a locally installed Ollama model with its full tag")
    folder.mkdir(parents=True, exist_ok=False)
    opts = {"temperature": 0, "seed": 42, "num_predict": 768, "num_ctx": 4096}
    for task in TASKS:
        for fmt in FORMATS:
            text = prompt(task, fmt)
            payload = {"model": model, "stream": False, "think": False, "options": opts,
                       "messages": [{"role": "user", "content": text}]}
            start = time.monotonic()
            request = Request(host + "chat", json.dumps(payload).encode(), {"Content-Type": "application/json"})
            try:
                with urlopen(request, timeout=180) as response:
                    result = json.load(response)
            except OSError as exc:
                raise SystemExit(f"Stopped at {task}/{fmt} for {model}. No score for incomplete run. {exc}") from exc
            record = dict(model=model, digest=local["digest"], prompt=text, options=opts,
                          answer=result["message"]["content"], tokens=result.get("eval_count"),
                          seconds=round(time.monotonic() - start, 3))
            (folder / f"{task}-{fmt}.json").write_text(json.dumps(record, indent=2) + "\n")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def integers(values, length, limit=255):
    require(isinstance(values, (list, tuple)) and len(values) == length
            and all(type(x) is int and 0 <= x <= limit for x in values), "Invalid coordinates or color")


def geometry(kind, values):
    if kind == "polygon":
        require(3 <= len(values) <= 64, "Expected 3..64 points")
        for point in values:
            integers(point, 2, 96)
    else:
        integers(values, 3 if kind == "circle" else 4, 96)


def draw_python(answer, path):
    # Interpret a small literal grammar. Model output is never executed.
    body = ast.parse(answer).body
    require(1 <= len(body) <= 64, "Expected 1..64 draw calls")
    image = Image.new("RGBA", (96, 96))
    draw = ImageDraw.Draw(image)
    methods = {"polygon": draw.polygon, "rectangle": draw.rectangle, "ellipse": draw.ellipse}
    for stmt in body:
        require(isinstance(stmt, ast.Expr) and isinstance(stmt.value, ast.Call), "Only draw calls allowed")
        call = stmt.value
        f = call.func
        require(isinstance(f, ast.Attribute) and isinstance(f.value, ast.Name) and f.value.id == "draw"
                and f.attr in methods and len(call.args) == 1 and len(call.keywords) == 1
                and call.keywords[0].arg == "fill", "Expected draw.shape(coords, fill=rgb)")
        points = ast.literal_eval(call.args[0])
        rgb = ast.literal_eval(call.keywords[0].value)
        integers(rgb, 3)
        geometry(f.attr, points)
        methods[f.attr](points, fill=tuple(rgb))
    image.save(path)


FIELDS = {"rect": ["x", "y", "width", "height"], "circle": ["cx", "cy", "r"], "polygon": ["points"]}


def draw_svg(answer, path):
    require("<!" not in answer, "Declarations forbidden")
    root = ET.fromstring(answer)
    prefix = "{http://www.w3.org/2000/svg}" if root.tag.startswith("{") else ""
    require(root.tag == prefix + "svg" and 1 <= len(root) <= 64
            and root.attrib == {"width": "96", "height": "96"}, "Expected 96x96 SVG")
    # Rebuild from checked attributes so arbitrary XML never reaches the renderer.
    clean = ET.Element("svg", root.attrib)
    for node in root:
        kind = node.tag.removeprefix(prefix)
        fields = FIELDS[kind]
        require(not len(node) and set(node.attrib) == set(fields) | {"fill"}
                and re.fullmatch("#[0-9A-Fa-f]{6}", node.attrib["fill"]), "Invalid SVG shape")
        if kind == "polygon":
            require(re.fullmatch("[0-9, ]+", node.attrib["points"]), "Invalid polygon")
            coords = [int(x) for x in node.attrib["points"].replace(",", " ").split()]
            geometry(kind, [coords[i:i+2] for i in range(0, len(coords), 2)])
        else:
            require(all(re.fullmatch("[0-9]+", node.attrib[k]) for k in fields), "Invalid SVG coordinate")
            geometry(kind, [int(node.attrib[k]) for k in fields])
        ET.SubElement(clean, kind, node.attrib)
    ET.ElementTree(clean).write(path)


def draw_iflow(task, answer, project):
    ops = json.loads(answer)
    require(isinstance(ops, list) and 2 <= len(ops) <= 65
            and ops[0] == {"action": "add-layer", "id": task}, "Invalid layer")
    for op in ops[1:]:
        kind = op["action"].removeprefix("draw-fill-")
        fields = ["cx", "cy", "radius"] if kind == "circle" else FIELDS[kind]
        require(op["action"] == "draw-fill-" + kind and op["path"] == "@" + task
                and set(op) == set(fields) | {"action", "path", "rgba"}, "Invalid drawing operation")
        integers(op["rgba"], 4)
        geometry(kind, op["points"] if kind == "polygon" else [op[k] for k in fields])
    cli("ops", "--width", "96", "--height", "96", "--ops-json", "-", "--out", project, data=answer)


def reference(task, path):
    # Sample analytic geometry at 4x4 subpixel centers, independently of all three rasterizers.
    image = Image.new("RGBA", (96, 96))
    for y in range(96):
        for x in range(96):
            if task == "walls":
                if 16 <= x < 80 and 40 <= y < 88:
                    rgb = (44, 50, 70) if 40 <= x < 56 and y >= 60 else (220, 182, 130)
                    image.putpixel((x, y), (*rgb, 255))
                continue
            if task == "badge" and ((44 <= x < 52 and 28 <= y < 68) or (28 <= x < 68 and 44 <= y < 52)):
                image.putpixel((x, y), (255, 255, 255, 255))
                continue
            count = 0
            for i in range(16):
                u, v = x + (i % 4 + .5) / 4, y + (i // 4 + .5) / 4
                if task == "roof":
                    count += 8 + .8 * abs(u - 48) <= v < 40
                else:
                    count += (u - 48)**2 + (v - 48)**2 <= 32**2
            if count:
                color = (188, 60, 45) if task == "roof" else (16, 120, 152)
                image.putpixel((x, y), (*color, round(count * 255 / 16)))
    image.save(path)


def score(folder, tmp):
    rows = []
    identity = None
    for task in TASKS:
        ref = tmp / "reference.iflow"
        reference(task, tmp / "reference.png")
        cli("new", "--from-image", tmp / "reference.png", "--out", ref)
        for fmt in FORMATS:
            record = json.loads((folder / f"{task}-{fmt}.json").read_text())
            require(record["prompt"] == prompt(task, fmt), "Prompt mismatch")
            meta = {k: record[k] for k in ("model", "digest", "options")}
            identity = identity or meta
            require(identity == meta, "Mixed model or settings")
            row = dict(task=task, format=fmt, score=0, tokens=record["tokens"], seconds=record["seconds"])
            rows.append(row)
            project = tmp / "answer.iflow"
            answer = record["answer"].strip()
            try:
                require(0 < len(answer) <= 16384, "Invalid response size")
                if fmt == "iflow":
                    draw_iflow(task, answer, project)
                else:
                    path = tmp / ("answer.svg" if fmt == "svg" else "answer.png")
                    (draw_svg if fmt == "svg" else draw_python)(answer, path)
                    cli("new", "--from-image", path, "--out", project)
                diff = json.loads(cli("inspect", "--in", project, "--against", ref))
                row.update(score=round(diff["similarity"], 6), changed_pixels=diff["changed_pixels"])
            except (ValueError, KeyError, TypeError, AttributeError, ET.ParseError, SyntaxError, RecursionError) as e:
                row["error"] = str(e)
    summary = {}
    for fmt in FORMATS:
        results = [r for r in rows if r["format"] == fmt]
        summary[fmt] = dict(mean=round(sum(r["score"] for r in results) / len(results), 6),
                            valid=sum("error" not in r for r in results),
                            seconds=round(sum(r["seconds"] for r in results), 3))
    return {**identity, "summary": summary, "tasks": rows}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path, help="Saved answers, or a new directory for --model")
    parser.add_argument("--model", help="Full local Ollama tag to run and record")
    args = parser.parse_args()
    if args.model:
        generate(args.model, args.folder)
    with tempfile.TemporaryDirectory() as temp:
        print(json.dumps(score(args.folder, Path(temp)), indent=2))
