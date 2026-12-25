"""Example autonomous artist. Uses visible space, event history and its own pending tasks."""

import math
import random


def garden(view):
    author = view["author"]
    rng = random.Random(f"{author}/{view['tick']}")
    rules = view["document"].get("rules", {})
    owned = {path for path, r in rules.items() if r.get("owner", {}).get("agent") == author}
    nodes = {node["selector"]: node for node in view["document"]["root"]["children"]}
    stems = sorted(p for p in owned & nodes.keys() if rules[p]["owner"]["role"] == "stem")
    blooms = sorted(p for p in owned & nodes.keys() if rules[p]["owner"]["role"] == "blossom")
    memory = dict(view["memory"])
    for event in view["events"]:
        kind = event.get("signal", {}).get("kind")
        if kind in ("storm", "sunrise"):
            memory["storm"] = kind == "storm"
    storm = memory.get("storm", False)
    opacity = 0.22 if storm else 1.0
    light = [
        dict(action="set-layer", path=p, opacity=opacity)
        for p in blooms
        if abs(nodes[p]["opacity"] - opacity) > 0.001
    ]
    if light:
        return dict(choices=[light], memory=memory)
    space = view["space"]["largest_empty"]
    tasks = [t for t in view["tasks"] if t["agent"] == author and t["driver"] in stems]
    if space:
        x, y, w, h = space
        # Move a damaged plant, including its attached flower, before planting more.
        if tasks and w >= 16 and h >= 24:
            return dict(
                choices=[[dict(action="set-layer", path=tasks[0]["driver"], offset=[x, y])]], memory=memory
            )
    if storm:
        return dict(memory=memory)
    colors = [[248, 110, 81], [255, 190, 67], [242, 151, 180], [241, 237, 194], [163, 153, 234]]
    color = rng.choice(colors)
    if space and w >= 16 and h >= 24 and len(stems) < 32:
        name = f"{author}_{view['head']+1}"
        stem, bloom = "@" + name, "@" + name + "_petals"
        # Prefer the bottom of open ground, with room for neighbours.
        position = [x + rng.randrange(w - 15), y + h - 24]
        petals = [
            [
                "circle",
                color,
                round(8 + 4 * math.cos(i * math.pi / 3)),
                round(7 + 4 * math.sin(i * math.pi / 3)),
                3,
            ]
            for i in range(6)
        ]
        ops = [
            dict(action="add-layer", id=name, width=16, height=24, name="Stem"),
            dict(action="set-layer", path=stem, offset=position),
            dict(
                path=stem,
                shapes=[
                    ["rect", [35, 125, 91], 7, 7, 2, 17],
                    ["poly", [57, 164, 107], [[7, 20], [1, 16], [0, 12], [5, 13], [8, 19]]],
                    ["poly", [98, 183, 108], [[8, 22], [10, 17], [15, 16], [13, 20]]],
                ],
            ),
            dict(action="assign", path=stem, agent=author, role="stem"),
            dict(action="protect", path=stem, minimum=0.4, mode="report"),
            dict(action="add-layer", id=bloom[1:], width=16, height=14, name="Blossom"),
            dict(
                path=bloom,
                shapes=petals + [["circle", [109, 56, 50], 8, 7, 3], ["circle", [255, 218, 100], 8, 7, 2]],
            ),
            dict(action="attach", path=bloom, source=stem, at=[0.5, 0], anchor=[0.5, 0]),
            dict(action="assign", path=bloom, agent=author, role="blossom"),
        ]
        return dict(choices=[ops], memory=memory)
    if blooms:
        # Once space runs out, vary one flower's center instead of stacking new layers.
        return dict(
            choices=[[dict(path=rng.choice(blooms), shapes=[["circle", color, 8, 7, 2]])]], memory=memory
        )
    return dict(memory=memory)
