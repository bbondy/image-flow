"""Translate published harbor choices into layered image-flow edits."""

import json
from math import sin
from pathlib import Path
import random

from benchmarks.harbor import DAYS
from tools.ensemble import cli, team, tile

W, H = 1280, 800


def rgb(code):
    return list(bytes.fromhex(code))


INK = rgb("172446")
DARK = rgb("101636")
WHITE = rgb("fff3ce")
GOLD = rgb("ffd476")
RED = rgb("ec6549")
TEAL = rgb("22747a")


def tone(a, b, f):
    return [round(x + (y - x) * f) for x, y in zip(a, b)]


def place(i):
    x = 93 + (i % 20) * 57 + (i // 20 % 2) * 17
    y = int(
        567
        - 43 * (i // 20)
        - max(0, 1 - abs(x - 680) / 520) * (41 + 27 * (i // 20))
        + 11 * sin(x / 67)
        + 7 * sin(i * 8)
    )
    return x, y


def setting(day, plots):
    r = random.Random(41)
    storm = day == 3
    night = day >= 5
    sky, light, water = map(
        rgb,
        (
            ("292455", "d95d72", "184575")
            if night
            else ("111e40", "7197ab", "216078") if storm else ("35548a", "ffb671", "258899")
        ),
    )
    s = []

    def poly(c, *a):
        s.append(["poly", c, list(zip(a[::2], a[1::2]))])

    def rect(c, *args):
        s.append(["rect", c, *args])

    def circle(c, *args):
        s.append(["circle", c, *args])

    sx, sy = 889, 164 if night else 184
    if not storm:
        for radius in (145, 125, 108, 92):
            circle([255, 203, 147, 18], sx, sy, radius)
        circle(WHITE if night else GOLD, sx, sy, 76)
        if night:
            for _ in range(170):
                x, y = r.randrange(W), r.randrange(320)
                if (x - sx) ** 2 + (y - sy) ** 2 > 81**2:
                    circle(WHITE + [r.randint(80, 230)], x, y, r.choice([1, 1, 1, 2]))
    for _ in range(22):
        x, y = r.randrange(-140, 1150), r.randrange(60, 360)
        n = r.randrange(64, 290)
        poly(
            (INK if storm else WHITE) + [r.randrange(45, 128)],
            x,
            y,
            x + n // 3,
            y - 5,
            x + n // 2,
            y - r.randint(6, 20),
            x + n * 2 // 3,
            y - 6,
            x + n,
            y - 4,
            x + n // 2,
            y + 2,
        )
    for i in range(3):
        mountain = tone(light, INK, 0.31 + i * 0.19)
        points = [[0, 600]]
        for x in range(0, W + 41, 40):
            points.append([x, int(285 + i * 78 + 84 * sin(x / 181 + i * 4) + r.randint(-42, 42))])
        s.append(["poly", mountain, points + [[W, 600]]])
    if not storm:
        for j in range(10):
            x = 204 + j * 22
            y = 160 - j * 6 + r.randrange(-18, 19)
            poly(INK, x - 12, y - 4, x - 4, y - 3, x, y, x + 7, y - 6, x + 14, y - 7, x, y + 4)
    # The island ridge follows the actual upper terrace.
    ridge = [place(i) for i in range(80, 100)]
    s.append(["poly", INK, [[0, 580], [36, 420]] + ridge + [[1250, 416], [1280, 595], [0, 595]]])
    for i in range(20):
        x, y = place(i + 80)
        poly(
            tone(INK, TEAL, r.random() * 0.46),
            x - 35,
            y,
            x + 30,
            y - 10,
            x + r.randint(-42, 40),
            582,
            x - 51,
            583,
        )
        for k in range(3):
            xx = x + r.randint(-36, 36)
            poly(INK, xx - 9, y, xx, y - r.randrange(44, 105), xx + 9, y)
    for j in range(3):
        for i in range(20):
            x, y = place(i + 20 * j)
            for _ in range(3):
                xx = x + r.randint(-33, 33)
                circle(tone(TEAL, INK, r.random() * 0.86), xx, y - r.randrange(20, 52), r.randrange(13, 31))
    rect(INK, 0, 568, W, 50)
    for x in range(10, W, 42):
        circle(DARK, x, 597, 15)
        rect(DARK, x - 15, 597, 30, 20)
        rect(GOLD if not storm else TEAL, x - 16, 573, 32, 2)
    sea = 481 if storm else 607
    if not storm:
        for x in range(10, W, 42):
            for _ in range(5):
                xx = x + r.randrange(34)
                rect(tone(INK, TEAL, r.random() * 0.58), xx, 543 + r.randrange(26), r.randrange(5, 25), 3)
        for k in range(16):
            rect(tone(INK, GOLD, 0.17), 615 - k * 3, 525 + 3 * k, 36 + k * 6, 2)
    for i in range(sea, H, 4):
        rect(tone(water, DARK, (i - sea) / (H - sea)), 0, i, W, 4)
    for _ in range(340):
        y = r.randint(sea, 795)
        x = r.randrange(W)
        c = (
            tone(light, WHITE, r.random())
            if abs(x - sx) < (y - sea) * 0.43 + r.randrange(10, 57)
            else r.choice([WHITE, TEAL, INK])
        )
        rect(c + [r.randint(40, 156)], x, y, r.randrange(4, 60), r.choice([1, 2, 3]))
    if night:
        for i, p in enumerate(plots[:20]):
            x, _ = place(i)
            for j in range(13 if p["use"] == "beacon" else 4):
                rect(
                    tone(rgb("193467"), GOLD, max(0.08, 0.7 - j / 19)),
                    x + r.randrange(-23, 9),
                    612 + j * 6,
                    r.randrange(4, 32),
                    2,
                )
    if storm:
        for _ in range(130):
            x, y = r.randrange(W), r.randrange(H)
            s.append(["line", WHITE + [99], x, y, x - 12, y + 26])
        poly(WHITE, 400, 0, 339, 106, 372, 92, 307, 206, 349, 111, 320, 121)
    else:
        for x, y, m in [(157, 716, 116), (1048, 692, 82), (1111, 742, 60), (392, 657, 43)]:
            poly(INK, x - m // 2, y - 12, x + m // 2, y - 12, x + m // 3, y, x - m // 3, y)
            rect(GOLD, x - m // 2, y - 13, m, 2)
            rect(INK, x, y - m - 9, 2, m)
            poly(WHITE, x - 3, y - m, x - m // 2, y - 19, x - 3, y - 15)
            poly(RED, x + 5, y - m * 3 // 4, x + m // 3, y - 16, x + 5, y - 20)
            rect(GOLD + [125], x - m // 3, y + 6, m * 2 // 3, 2)
    return s, [sky, light, 395]


def building(i, p, day):
    r = random.Random(i * 91 + 33)
    role = p["use"]
    night = day >= 5
    storm = day == 3
    col = rgb(
        dict(coral="ee7655", honey="f3b756", ivory="ffebbd", jade="62b6a1", blue="6189bb")[p["paint"]]
    )
    if p["changes"]:
        col = rgb(
            dict(
                home="fbaf71",
                orchard="69a990",
                mill="ffe5ab",
                market="ee715a",
                beacon="fff0be",
                cistern="73c7c0",
                shrine="eb9f9b",
                workshop="889bc3",
            )[role]
        )
    wall = tone(col, INK, (0.55 if i >= 60 else 0.32) if night else 0.52 if storm else r.random() * 0.19)
    shade = tone(wall, INK, 0.59)
    roof = r.choice([RED, TEAL, INK, shade])
    lit = GOLD if night and (i < 60 or role == "beacon") else INK
    s = []

    def rect(c, *a):
        s.append(["rect", c, *a])

    def circle(c, *a):
        s.append(["circle", c, *a])

    def poly(c, *a):
        s.append(["poly", c, list(zip(a[::2], a[1::2]))])

    top = 123 - 11 * p["height"] - r.randint(0, 14)
    if role in ("beacon", "shrine"):
        top -= 23
    if not p["built"]:
        for x in range(0, 64, 9):
            rect(WHITE + [130], x, r.randrange(115, 146), r.randrange(6, 14), 2)
        return s
    left = r.randrange(2, 11)
    right = r.randrange(40, 48)
    cx = (left + right) // 2
    rect(wall, left, top, right - left, 144 - top)
    rect(shade, right, top, 62 - right, 144 - top)
    rect(INK, left, 142, 62 - left, 4)
    rect(tone(wall, WHITE, 0.44), left, top, 3, 142 - top)
    rect(INK, left, top, right - left, 3)
    for y in range(top + 10, 132, 15):
        for x in (left + 7, cx, right - 8):
            rect(shade, x - 1, y, 7, 10)
            rect(lit, x, y, 4, 8)
            circle(lit, x + 2, y, 2)
        rect(INK, right + 4, y, 4, 8)
        rect(tone(wall, WHITE, 0.37), left, y + 10, right - left, 2)
    rect(INK, cx - 5, 134, 11, 10)
    circle(INK, cx, 134, 5)
    if night and i < 42:
        rect(GOLD, cx - 3, 134, 5, 9)
    if role == "orchard":
        for x in (14, 31, 48):
            rect(INK, x, top - 16, 3, 18)
            circle(INK, x + 3, top - 17, 12)
            circle(TEAL, x, top - 19, 11)
            circle(rgb("95be75"), x - 3, top - 22, 7)
            for _ in range(4):
                circle(GOLD, x + r.randint(-6, 6), top - r.randint(14, 25), 2)
    elif role == "beacon":
        rect(INK, cx - 10, top - 24, 21, 25)
        rect(GOLD, cx - 7, top - 19, 15, 15)
        poly(RED, cx - 14, top - 22, cx, top - 36, cx + 14, top - 22)
        circle(WHITE, cx, top - 12, 5)
    elif role == "shrine" or p["roof"] == "dome":
        circle(roof, cx, top, 17)
        rect(GOLD, cx - 1, top - 25, 2, 11)
        circle(GOLD, cx, top - 24, 3)
        rect(wall, left, top, right - left, 5)
    elif role == "cistern":
        rect(shade, left + 5, top - 12, 37, 13)
        s.append(["ellipse", TEAL, cx + 4, top - 12, 18, 5])
        s.append(["ellipse", rgb("9ce3d3"), cx + 4, top - 12, 14, 3])
        rect(GOLD, right + 5, top - 14, 2, 38)
    elif role == "mill":
        for dx, dy in ((18, 8), (-8, 18), (-18, -8), (8, -18)):
            poly(WHITE, cx, top - 8, cx + dx, top + dy - 8, cx + dx - dy // 3, top + dy + dx // 3 - 8)
        circle(RED, cx, top - 8, 4)
    else:
        h = 32 if p["roof"] == "spire" else r.randrange(14, 23)
        poly(roof, left - 3, top, cx, top - h, right + 3, top)
        poly(INK, cx, top - h, cx + 14, top - h, 64, top, right + 3, top)
        if role == "market":
            for j in range(7):
                rect(RED if j % 2 else WHITE, left + j * 6, top + 17, 6, 7)
        if role == "workshop":
            rect(INK, right, top - h - 4, 6, h)
    if role == "workshop":
        circle(INK, right, 123, 11)
        circle(GOLD, right, 123, 9)
        circle(shade, right, 123, 7)
        for dx, dy in ((7, 7), (7, -7), (0, 9), (9, 0)):
            s.append(["line", GOLD, right - dx, 123 - dy, right + dx, 123 + dy])
    if p["motif"] == "diamond":
        poly(GOLD, cx - 4, top, cx, top - 4, cx + 4, top, cx, top + 4)
    elif p["motif"] == "stripe":
        rect(GOLD, left, top, right - left, 2)
    else:
        circle(GOLD, cx, top, 4)
        if p["motif"] == "moon":
            circle(roof, cx + 2, top - 1, 3)
    if night and day >= 6 and p["received"] >= 38 and i % 3 == 0:
        rect(INK, 9, top - 43, 1, 46)
        poly(RED, 10, top - 43, 28, top - 39, 10, top - 34)
        if day == 7:
            for xx in range(6, 62, 11):
                circle(GOLD, xx, int(top - 26 + 6 * sin(xx / 20)), 2)
    return s


def publish(root, day):
    world = json.loads((root / f"day{day}.json").read_text())
    plots = world["plots"]
    p = root / "city.iflow"
    if not p.exists():
        cli("new", "--width", str(W), "--height", str(H), "--out", p)
    status = team(p)
    if status["version"] == day - 1:
        parts = []

        def add(key, name, author, why, size, offset, shapes, gradient=None):
            offer = dict(id=key, subject=name, size=size, shapes=shapes)
            if gradient:
                offer["gradient"] = gradient
            ops = tile(offer, dict(offset=offset))
            if day > 1:
                ops.insert(0, dict(action="delete-node", path="@" + key))
            parts.append(dict(author=author, why=why, ops=ops))

        add("island", DAYS[day - 1], "printmaker", world["brief"], [W, H], [0, 0], *setting(day, plots))
        for i in range(99, -1, -1):
            a = plots[i]
            x, y = place(i)
            why = a["why"]
            if a["changes"]:
                why += f" Local policy switched from {a['initial']} to {a['use']} to avoid duplication."
            if not a["built"]:
                why = "The storm submerged this plot."
            add(f"plot{i}", a["name"], a["agent"], why, [66, 150], [x - 32, y - 144], building(i, a, day))
        result = team(p, action="merge", expect=day - 1, parts=parts, analyze=False, apply=True)
        if not result["applied"]:
            raise RuntimeError(result["error"])
    elif status["version"] != day:
        raise ValueError("Unexpected history. Render days in order into a fresh folder.")
    for ext in ("png", "svg"):
        cli("render", "--in", p, "--out", root / f"day{day}.{ext}")


if __name__ == "__main__":
    import sys

    root = Path(sys.argv[1])
    for d in range(team(root / "city.iflow")["version"] + 1 if (root / "city.iflow").exists() else 1, 8):
        publish(root, d)
