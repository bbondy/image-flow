"""Reproduce the Cocodona merge conflict. No model or external dependencies."""

import json
from pathlib import Path
from tempfile import TemporaryDirectory
from tools.council import negotiate
from tools.ensemble import cli, team

OUT = Path("benchmarks/runs/switchbacks")


def saguaro(name, x, y):
    path = "@" + name
    shapes = [
        ([42, 36, 65], "M0 264L88 255L160 260L86 273Z"),
        (
            [26, 55, 66],
            "M61 262V165Q12 165 12 122V79Q12 63 24 63Q36 63 36 79V120Q36 137 61 137V23Q61 2 78 2Q96 2 96 23V99Q120 99 120 72V49Q120 34 131 34Q143 34 143 49V78Q143 123 96 127V262Z",
        ),
        (
            [38, 90, 85],
            "M61 259V159Q16 159 16 119V78Q16 65 24 65L24 117Q24 151 67 148V24Q67 6 81 6L75 256Z",
        ),
        ([63, 128, 105], "M87 236L87 102Q125 102 125 74V42L132 37L132 75Q132 113 91 113Z"),
        (
            [251, 171, 91],
            "M61 122L61 23Q61 2 78 2L68 11L64 21ZM12 123V80Q12 65 24 63L16 75ZM120 68V49Q120 34 131 34L124 43Z",
        ),
        ([237, 98, 69], "M67 7L57 2L72 3L75 0L78 5L88 0L83 8Z"),
    ]
    return [
        dict(action="add-layer", id=name, width=162, height=275),
        dict(action="set-layer", path=path, offset=[x, y]),
    ] + [dict(action="draw-path", path=path, d=d, fill=ink) for ink, d in shapes]


def main():
    OUT.mkdir(exist_ok=True, parents=True)
    with TemporaryDirectory() as tmp:
        p = Path(tmp) / "trail.iflow"
        cli("ops", "--width", "1440", "--height", "900", "--ops-json", "samples/cocodona.json", "--out", p)
        offers = [
            dict(
                author="west",
                choices=[
                    dict(why="Frame the bend", ops=saguaro("west", 210, 526)),
                    dict(why="Plant on the near rim", ops=saguaro("west", 5, 430)),
                ],
            ),
            dict(
                author="east",
                choices=[
                    dict(why="Echo the first cactus", ops=saguaro("east", 555, 452)),
                    dict(why="Move off the route onto the far bank", ops=saguaro("east", 1165, 406)),
                ],
            ),
        ]
        for i, decision in enumerate(json.loads(Path("samples/cocodona-memory.json").read_text())):
            team(p, action="remember", expect=i, author="artist", memory=decision)
        guard = dict(
            kind="decision",
            id="route",
            why="Keep the switchbacks legible",
            check=dict(type="visibility", path="@trail", minimum=0),
        )
        start = team(p, action="remember", expect=2, author="artist", memory=guard)
        a, b = [o["choices"][0]["ops"] for o in offers]
        variants = dict(
            west=a,
            east=b,
            both=a + b,
            threshold=a + offers[1]["choices"][1]["ops"],
            settled=offers[0]["choices"][1]["ops"] + offers[1]["choices"][1]["ops"],
        )
        measures = dict(original=start["checks"]["route"]["visible"])
        for name, ops in variants.items():
            measures[name] = team(p, action="preview", ops=ops)["checks"]["route"]["visible"]
            cli(
                "ops",
                "--in",
                p,
                "--ops-json",
                "-",
                "--out",
                Path(tmp) / "view.iflow",
                "--render",
                OUT / (name + ".png"),
                data=ops,
            )
        print(measures, flush=True)
        guard["check"]["minimum"] = 0.79
        team(p, action="remember", expect=3, author="artist", memory=guard)

        def keeper(view):
            if not view["preview"]["ok"]:
                return (1, "The lower bend is blocked. Move the eastern cactus to the far bank.")

        def ranger(view):
            if view["preview"]["ok"] and view["parts"][0]["ops"][1]["offset"] == [210, 526]:
                return (0, "The western cactus stands on the trail at the first flag. Move it left.")

        review = negotiate(p, offers, {"keeper": keeper, "ranger": ranger}, expect=4, publish=True)
        assert review["accepted"] and review["transcript"][0]["conflict"]["only_together"]
        cli("render", "--in", p, "--out", OUT / "settled.png")
        (OUT / "review.json").write_text(
            json.dumps(dict(visible=measures, review=review["transcript"]), indent=2) + "\n"
        )


if __name__ == "__main__":
    main()
