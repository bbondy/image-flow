"""Offline checks for the print lab. Requires Pillow."""

from pathlib import Path
from tempfile import TemporaryDirectory
from unittest import TestCase, main

from PIL import Image

from benchmarks import art_memory, five, print_jury, refine


class Refinement(TestCase):
    def test_anonymous_ballots(self):
        votes = []
        for order, lens in zip(five.orders(1), refine.LENSES):
            raw = dict(
                rank=[order.index(i) + 1 for i in five.FIVE],
                reason="contour",
                fix="lift eyes",
                weak="focus",
                best={k: order.index(2) + 1 for k in refine.PARTS},
            )
            votes.append(refine.ballot(raw, order, lens))
            for invalid in (dict(rank=[1, 2, 3, 4, 4]), dict(best={"body": 2}), dict(weak="other")):
                with self.assertRaises(ValueError):
                    refine.ballot(dict(raw, **invalid), order, lens)
        score = refine.selection(1, votes)
        self.assertEqual(score["elite"], [1, 2, 3])
        self.assertEqual(score["best"]["focus"], 2)
        self.assertGreater(refine.budget(2, score)[1], refine.budget(2, dict(score, agreement=1))[1])
        self.assertGreater(refine.budget(2, dict(score, close=True))[0], refine.budget(2, score)[0])
        records = [dict(rounds=[dict(ballots=votes, score=score)])]
        memory = art_memory.learn(records, [dict(subject="bird", approach="team", why="wings")])
        self.assertEqual(memory["weak_layers"], {"focus": 5})
        self.assertEqual(memory["human_preferences"][0]["why"], "wings")

    def test_compatibility_and_heritage(self):
        def circle(x):
            return [["circle", [10, 20, 30], x, 90, 20]]

        def source(x):
            return dict(body=circle(x), focus=circle(x), world=circle(100), front=circle(900))

        candidates = [source(90), source(300), source(100)]
        score = dict(elite=[1, 2, 3], best=dict(world=3, body=1, focus=2, front=1))
        parents, checks = refine.breed(candidates, score)
        self.assertFalse(checks[0]["accepted"])
        self.assertEqual(parents[3]["focus"], 1)
        self.assertEqual(parents[3]["world"], 3)
        score["best"]["focus"] = 3
        parents, checks = refine.breed(candidates, score)
        self.assertTrue(checks[0]["accepted"])
        self.assertEqual(parents[3]["focus"], 3)
        layer = Image.new("L", (1, 1), 255)
        self.assertFalse(refine.compatible(layer, layer, layer))

    def test_budget_counts_cached_input_and_retries(self):
        def cost(total, output):
            return dict(
                usage=dict(
                    input_tokens=total - output, output_tokens=output, cached_input_tokens=total - output
                )
            )

        row = dict(costs=[cost(500000, 10000), cost(400000, 10000)])
        extra = dict(costs=[cost(1, 0)])
        data = dict(rounds=[row, extra])
        self.assertEqual(print_jury.select(data, "budget")["stage"], 1)
        self.assertEqual(print_jury.select(data, "full")["total"], 900001)
        with self.assertRaises(ValueError):
            print_jury.select(dict(rounds=[cost(50000, 20001)]), "budget")

    def test_compare_arms(self):
        order = ["refined", "team", "solo"]
        ballot = print_jury.choose(dict(rank=[3, 1, 2], reason="lighting"), order)
        self.assertEqual(ballot["rank"], ["solo", "refined", "team"])
        with self.assertRaises(ValueError):
            print_jury.verdict([ballot] * 4, order)
        row = dict(score=print_jury.verdict([ballot] * 5, order), ballots=[ballot] * 5)
        learned = art_memory.learn([], panels=[dict(full=row)])
        self.assertEqual(learned["comparisons"][0]["winner"], "solo")

    def test_revision(self):
        base = {k: [["circle", [20, 40, 60], 2, 2, 1]] for k in refine.PARTS}
        changed = refine.change(base, dict(add={"body": [["rect", [1, 2, 3], 2, 2, 3, 3]]}))
        self.assertEqual(len(changed["body"]), 2)
        self.assertEqual(len(base["body"]), 1)
        for invalid in ({}, {"put": {"extra": [1]}}, {"action": "remove"}):
            with self.assertRaises(ValueError):
                refine.change(base, invalid)
        with TemporaryDirectory() as tmp:
            path = Path(tmp) / "test.png"
            refine.render(changed, path)
            refine.zoom(path, [0, 0], path)
            with Image.open(path) as im:
                self.assertEqual(im.size, (720, 480))


if __name__ == "__main__":
    main()
