"""Rebuild the First Snow mixer with a fixed solo reference and 125 team variants."""

from argparse import ArgumentParser
from concurrent.futures import ThreadPoolExecutor
from itertools import product
from pathlib import Path
import shutil

from benchmarks import atelier, commons
from benchmarks.five_review import read

SITE = Path(__file__).parent / "runs/first-snow"


def build(out):
    out.mkdir(parents=True)
    rounds = read(SITE / "record.json")["rounds"]
    if [r["score"]["winner"] for r in rounds] != [4, 3, 1, 4]:
        raise ValueError("The mixer labels refer to the original First Snow run")

    def render(key):
        base = {}
        for stage, i in zip(rounds, key):
            proposal = stage["proposals"][i - 1]
            base = commons.change(base, proposal["response"])
        name = f"1-{key[0]}" if len(key) == 1 else "".join(map(str, key[1:]))
        atelier.render(commons.layers(base), out / f"{name}.png")

    with ThreadPoolExecutor(4) as pool:
        choices = range(1, 6)
        list(pool.map(render, product(choices)))
        list(pool.map(render, product([4], choices, choices, choices)))
    if (out / "314.png").read_bytes() != (SITE / "final.png").read_bytes():
        raise ValueError("Mixed winner differs from the published print")
    shutil.copyfile(SITE / "solo.png", out / "solo.png")
    shutil.copyfile(SITE / "index.html", out / "gallery.html")
    shutil.copyfile(Path(__file__).with_suffix(".html"), out / "index.html")


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("out", type=Path)
    build(parser.parse_args().out)
