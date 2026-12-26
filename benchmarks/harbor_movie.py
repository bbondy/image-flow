"""Rebuild the seven daily commits as a two-minute GIF, ten plots per frame."""

import json
import sys
from pathlib import Path

from benchmarks.harbor_print import W, H
from tools.ensemble import cli


def movie(root):
    history = json.loads(cli("history", "--project", root / "city.iflow"))
    if history["head"] != 7:
        raise ValueError("Expected seven complete days")
    ops = []
    for day, rev in enumerate(history["revisions"][1:8], 1):
        for j, part in enumerate(rev["parts"]):
            first = part["start"]
            changes = rev["ops"][first : first + part["count"]]
            # Keep untouched plots in their original z-order during the transition.
            if day > 1:
                changes.append(dict(action="move-node", path=changes[0]["path"], index=j))
            ops.extend(changes)
            if j and j % 10 == 0:
                delay = 130 if j < 100 else 544 + int(day <= 2)
                ops.append(dict(action="frame", delay_cs=delay))
    cli(
        "ops",
        "--width",
        str(W),
        "--height",
        str(H),
        "--ops-json",
        "-",
        "--animate",
        root / "week.gif",
        "--out",
        root / "movie.iflow",
        data=ops,
    )


if __name__ == "__main__":
    movie(Path(sys.argv[1]))
