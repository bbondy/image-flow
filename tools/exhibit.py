"""Export a self-contained offline collaboration inspector from a session history."""

import argparse
import base64
import gzip
import json
from pathlib import Path
from tempfile import TemporaryDirectory

from tools.ensemble import cli


def frames(project, include_initial=True):
    history = json.loads(cli("history", "--project", project))
    cursor = history["head"]
    branch = []
    while cursor > 0:
        rev = history["revisions"][cursor]
        branch.append((cursor, rev))
        if not 0 <= rev["parent"] < cursor:
            raise ValueError("Invalid parent")
        cursor = rev["parent"]
    if include_initial or not branch:
        branch.append((0, history["revisions"][0]))
    with TemporaryDirectory() as folder:
        for i, rev in reversed(branch):
            copy = Path(folder) / f"view{i}.iflow"
            cli("history", "--project", project, "--branch", copy, "--at", str(i))
            svg = copy.with_suffix(".svg")
            cli("render", "--in", copy, "--out", svg)
            events = {}
            for part in rev.get(
                "parts", [dict(author=rev.get("author", "initial"), start=0, count=len(rev.get("ops", [])))]
            ):
                ops = rev["ops"][part["start"] : part["start"] + part["count"]]
                paths = {op["path"] for op in ops if "path" in op} | {
                    "@" + op["id"] for op in ops if "id" in op
                }
                for path in sorted(paths):
                    events.setdefault(path[1:], []).append(
                        dict(author=part["author"], why=part.get("why", ""), count=len(ops))
                    )
            note = rev.get("studio", rev.get("memory", rev.get("signal", {})))
            if note.get("kind") == "review" and isinstance(note.get("objections"), list):
                messages = [
                    f"{o.get('reviewer')}: {o.get('why')}"
                    for o in note["objections"]
                    if isinstance(o, dict)
                ]
                detail = " · ".join(messages) or note.get("error") or "Review completed without objections."
            elif "studio" in rev:
                detail = note["kind"] + " · " + note.get("why", note.get("style", ""))
                if "path" in note and isinstance(note["path"], str):
                    events.setdefault(note["path"][1:], []).append(
                        dict(author=rev["author"], why=detail, count=0)
                    )
            elif "memory" in rev:
                detail = note["why"]
                check = note.get("check", {})
                if "path" in check:
                    events.setdefault(check["path"][1:], []).append(
                        dict(author=rev["author"], why=detail, count=0)
                    )
            else:
                detail = (
                    json.dumps(note, ensure_ascii=False)
                    if note
                    else f"{rev.get('changed_pixels',0):,} changed pixels"
                )
            yield dict(
                svg=svg.read_text(),
                revision=i,
                events=events,
                title="Revision " + str(i),
                detail=detail,
                author=rev.get("author", "initial"),
            )


def export(path, data):
    template = Path(__file__).with_name("exhibit.html").read_text()
    packed = gzip.compress(json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode(), mtime=0)
    path.write_text(template.replace("__PAYLOAD__", base64.b64encode(packed).decode()))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    if args.output.suffix != ".html" or args.output.exists():
        parser.error("Choose a new .html file")
    export(args.output, dict(title=args.project.stem, frames=list(frames(args.project))))
