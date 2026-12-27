"""Verify session logs and export public, replayable records and lossless artwork."""

import argparse
import json
from pathlib import Path
import shutil
import tempfile

from PIL import Image

from benchmarks import commons, five_review, print_jury, refine_review, study
from benchmarks.five_review import read


def check_panel(root, panel, records):
    ids = set()
    for mode in print_jury.MODES:
        row = panel[mode]
        if row["picks"] != {k: print_jury.select(v, mode) for k, v in records.items()}:
            raise ValueError("Wrong budget checkpoint")
        if print_jury.verdict(row["ballots"], row["priority"]) != row["score"]:
            raise ValueError("Panel outcome changed")
        for i, vote in enumerate(row["ballots"], 1):
            files = sorted((root / "panel" / "private").glob(f"blind-{mode}{i}-*.json"))
            answer = read(files[-1])
            ids.add(answer["thread"])
            j = i % 3
            order = row["priority"][j:] + row["priority"][:j]
            if print_jury.choose(answer["response"], order) != vote:
                raise ValueError("Panel vote changed")
    if len(ids) != 10:
        raise ValueError("Expected fresh panel per mode")


def export(root, out):
    records = print_jury.records(root)
    panel = read(root / "panel.json")
    check_panel(root, panel, records)
    five_review.audit_live(root / "team", records["team"])
    refine_review.audit(root / "refined", records["refined"])
    out.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory() as tmp:
        proof = Path(tmp)
        five_review.replay(records["team"], proof / "team", source=root / "team")
        five_review.replay_solo(root / "solo", records["team"], proof)
        refine_review.replay(records["refined"], proof / "refined", source=root / "refined")
        for arm, record in records.items():
            rows = record["rounds"]
            for stage, row in enumerate(rows, 1):
                if arm == "solo":
                    paths = [proof / f"solo-{stage}.png"]
                elif arm == "team":
                    paths = [proof / "team" / f"{stage}-{p['id']}.png" for p in row["proposals"]]
                else:
                    paths = list((proof / arm / f"round-{stage}").glob("*.png"))
                for path in paths:
                    key = (
                        f"{arm}-{stage}-{path.stem}"
                        if arm == "refined"
                        else (path.stem if arm == "solo" else "team-" + path.stem)
                    )
                    target = out / (key + ".webp")
                    with Image.open(path) as image:
                        image.save(target, lossless=True, method=2)
                        with Image.open(target) as stored:
                            if image.convert("RGBA").tobytes() != stored.convert("RGBA").tobytes():
                                raise ValueError("WebP changed pixels")
            commons.save(out / f"{arm}.json", record)
    commons.save(out / "panel.json", panel)
    return dict(
        panel=panel,
        brief=study.SUBJECTS[root.name],
        steps={a: print_jury.checkpoints(d) for a, d in records.items()},
        rounds={
            a: [
                {k: r[k] for k in ("ballots", "score", "plan", "sources", "checks", "targets") if k in r}
                | {"issues": [p["fix"]["issue"] for p in r["proposals"] if "fix" in p]}
                for r in records[a]["rounds"]
            ]
            for a in ("team", "refined")
        },
    )


def build(folder, out, subjects):
    out.mkdir(parents=True, exist_ok=True)
    templates = Path(__file__).parent / "runs" / "print-lab"
    if templates.resolve() != out.resolve():
        for name in ("index.html", "gallery.js"):
            shutil.copyfile(templates / name, out / name)
    index = {}
    for subject in subjects:
        index[subject] = export(folder / subject, out / subject)
        print(subject, "verified", flush=True)
    (out / "prints.js").write_text(
        "const prints = " + json.dumps(index, ensure_ascii=False, indent=1) + ";\n"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("out", type=Path)
    parser.add_argument("--subjects", nargs="+", choices=study.SUBJECTS, default=list(study.SUBJECTS))
    args = parser.parse_args()
    build(args.folder, args.out, args.subjects)
