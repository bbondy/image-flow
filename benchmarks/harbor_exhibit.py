import json
import sys
from pathlib import Path
from benchmarks.harbor import DAYS, HERE
from tools.exhibit import frames, export

NOTES = [
    "100 artists worked independently. All 100 picked cisterns.",
    "Local policies looked for duplicated services and switched uses. All eight appeared.",
    "A storm submerged 40 plots. The upper terraces kept trading.",
    "100 new artists got the original neighbors’ advice. 99 chose orchards. Find plot 98.",
    "The brief changed. Amber light on the waterfront, indigo on the hills.",
    "Roofs with enough deliveries earned signal flags. Trade continued uphill.",
    "Lantern night. Follow a building back to its original designer.",
]


def exhibit(root):
    days = list(frames(root / "city.iflow", include_initial=False))
    if len(days) != 7:
        raise ValueError("Expected a completed week")
    original = json.loads((root / "day1.json").read_text())["plots"]
    for day, frame in enumerate(days, 1):
        state = json.loads((root / f"day{day}.json").read_text())
        frame.update(title=DAYS[day - 1], detail=NOTES[day - 1], exchanges=state["exchanges"])
        for i, p in enumerate(state["plots"]):
            log = frame["events"][f"plot{i}"][0]
            log.update(
                use=p["use"] if p["built"] else "submerged",
                initial=p["initial"],
                name=p["name"],
                advice=original[i - 1]["advice"],
                received=p["received"],
                changes=p["changes"],
            )
    export(
        HERE / "index.html",
        dict(
            title="The rainmakers",
            frames=days,
            focus="plot98",
            comparison=json.loads((HERE / "scores.json").read_text()),
        ),
    )


if __name__ == "__main__":
    exhibit(Path(sys.argv[1]))
