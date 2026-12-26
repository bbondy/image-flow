"""Draw the same two streets for all 30-plot comparison arms."""

import math
import random
from benchmarks.harbor_print import GOLD, INK, WHITE, RED, building, rgb, tone

W, H = 1080, 520


def site(i):
    row = i // 15
    j = i % 15 if row == 0 else 14 - i % 15
    x = 68 + 66 * j + row * 18
    hill = math.exp(-(((x - 451) / 300) ** 2))
    y = round(313 + 57 * row - hill * (87 - 64 * row) + math.sin(x / 37) * 7)
    return x, y


def scenery():
    rng = random.Random(17)
    shapes = []

    def poly(c, *coords):
        shapes.append(["poly", c, list(zip(coords[::2], coords[1::2]))])

    def rect(c, *coords):
        shapes.append(["rect", c, *coords])

    def disc(c, *coords):
        shapes.append(["circle", c, *coords])

    path = "@quay"
    ops = [
        dict(action="add-layer", id="quay", name="The copper strait"),
        dict(
            action="gradient-layer",
            path=path,
            from_point=[0, 0],
            to_point=[0, 300],
            stops=[[0, *rgb("1f2559")], [0.37, *rgb("73487c")], [0.76, *rgb("f78269")], [1, *GOLD]],
        ),
    ]
    for _ in range(95):
        x, y = rng.randrange(W), rng.randrange(160)
        disc(tone(WHITE, INK, rng.random() * 0.55), x, y, 1)
    for x, y in [(135, 88), (369, 61), (887, 45), (912, 109), (536, 25)]:
        poly(
            GOLD,
            x,
            y - 7,
            x + 1,
            y - 1,
            x + 6,
            y,
            x + 1,
            y + 1,
            x,
            y + 6,
            x - 1,
            y + 1,
            x - 6,
            y,
            x - 1,
            y - 1,
        )
    disc(rgb("ffcf81"), 749, 143, 79)
    disc(rgb("ffe6a3"), 749, 143, 72)
    disc(WHITE, 749, 143, 67)
    for x, y, n in [
        (54, 115, 135),
        (131, 123, 103),
        (353, 95, 134),
        (682, 126, 74),
        (799, 157, 151),
        (880, 147, 109),
    ]:
        poly(
            rgb("ffad7b"),
            x,
            y,
            x + n // 4,
            y - 2,
            x + 4 * n // 9,
            y - 9,
            x + 5 * n // 9,
            y - 8,
            x + 2 * n // 3,
            y - 4,
            x + n,
            y,
            x + n // 2,
            y + 3,
        )
        poly(rgb("fb7871"), x, y, x + n // 3, y - 4, x + n, y, x + n // 2, y + 3)
    for j, c in enumerate(("b35f78", "714578", "403563")):
        pts = [[0, 359]]
        for x in range(0, W + 31, 30):
            y = round(175 + 42 * j + 44 * math.sin(x / 84 + j * 1.5) + rng.randint(-20, 19))
            pts.append([x, y])
        shapes.append(["poly", rgb(c), pts + [[W, 370]]])
        for i in range(3, len(pts) - 1, 4):
            x, y = pts[i]
            poly(tone(rgb(c), GOLD, 0.31), x - 30, pts[i - 1][1], x, y, x + 7, y + 13, x - 5, y + 6)
    for i in range(8):
        x, y = 194 + i * 17, 84 - i * 4 + rng.randrange(-8, 9)
        poly(
            INK, x - 10, y - 3, x - 4, y - 2, x, y + 2, x + 6, y - 4, x + 11, y - 5, x + 6, y - 2, x, y + 5
        )
    ridge = [[0, 375]]
    for i in range(15):
        x, y = site(i)
        ridge.append([x, y - 20])
        for k in range(4):
            xx = x + rng.randint(-40, 40)
            poly(INK, xx - 7, y, xx, y - rng.randint(46, 107), xx + 7, y)
    shapes.append(["poly", INK, ridge + [[W, 371], [W, 414], [0, 414]]])
    for _ in range(155):
        x = rng.randrange(W)
        disc(rng.choice([rgb("205064"), rgb("15616c"), INK]), x, rng.randint(308, 372), rng.randint(10, 24))
    rect(INK, 0, 377, W, 38)
    for x in range(0, W, 36):
        rect(rgb("b36260"), x, 386, 32, 2)
        disc(rgb("0f183b"), x + 15, 406, 12)
        rect(rgb("0f183b"), x + 3, 406, 24, 9)
        if x % 108 == 0:
            rect(INK, x + 15, 370, 2, 17)
            disc(GOLD, x + 16, 369, 3)
    for y in range(415, 520):
        rect(tone(rgb("226887"), INK, (y - 415) / 105), 0, y, W, 1)
    for _ in range(470):
        x, y = rng.randrange(W), rng.randrange(415, H)
        glow = abs(x - 749) < 24 + (y - 415) * 0.46
        col = GOLD if glow else rng.choice([INK, rgb("59a1a4"), rgb("214a78")])
        rect(col, x, y, rng.randrange(4, 35), rng.choice([1, 1, 2]))
    for x, y, h in [(105, 475, 86), (878, 489, 66), (959, 468, 45), (436, 449, 26)]:
        poly(INK, x - h // 2, y - 9, x + h // 2, y - 9, x + h // 3, y, x - h // 3, y)
        rect(GOLD, x - h // 2, y - 10, h, 2)
        rect(INK, x, y - h, 2, h - 9)
        poly(WHITE, x - 3, y - h, x - h // 2, y - 13, x - 3, y - 14)
        poly(RED, x + 5, y - h * 3 // 4, x + h // 3, y - 14, x + 5, y - 15)
        for k in range(3):
            rect(rgb("9b7783"), x - h // 4 + 4 * k, y + 3 + 5 * k, h // 2, 2)
    return ops + [dict(path=path, shapes=shapes)]
