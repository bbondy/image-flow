"""No model calls. Verify the controls and scoring of the Moonpool experiment."""

from collections import Counter
from unittest import TestCase, main

from benchmarks import scale, scale_review as review


class Experiment(TestCase):
    def test_schedule(self):
        for n in scale.SIZES:
            steps = list(scale.schedule(n))
            self.assertEqual(steps, list(scale.schedule(n)))
            self.assertEqual(len(steps[0][1]), 1)
            self.assertLessEqual(max(len(ids) for _, ids in steps), 3)
            for t in {t for t, _ in steps}:
                people = sorted(i for turn, ids in steps if t == turn for i in ids)
                self.assertEqual(people, list(range(1, n + 1)))

    def test_orders(self):
        for size in (2, 4, 7):
            names = list(range(size))
            orders = list(review.orders(names))
            self.assertEqual(len(orders), max(8, size * 2))
            for column in zip(*orders):
                self.assertEqual(Counter(column), {n: len(orders) // size for n in names})
            for a in names:
                for b in names:
                    if a != b:
                        self.assertEqual(sum(r.index(a) < r.index(b) for r in orders), len(orders) // 2)

    def test_scores(self):
        ballots = [{"rank": [1, 5]}, {"rank": [5, 1]}]
        self.assertEqual(review.ratings(ballots)[1], dict(mean=1.5, wins=1, votes=2))
        with self.assertRaises(ValueError):
            review.ratings(ballots + [{"rank": [5, 5]}])

    def test_replay_and_limits(self):
        event = dict(
            id=1,
            turn=1,
            batch=1,
            response={"put": [dict(id="layer", z=2, shapes=[[1, 1, 50, 50, 30]])]},
            usage=dict(input_tokens=100, cached_input_tokens=0, output_tokens=35),
            seconds=1,
            error="",
        )
        scale.apply(event, {}, {}, [])
        self.assertEqual(review.audit([event], 1)["shapes"], 1)
        for tampered in [
            dict(event, changed=[]),
            dict(event, seconds=scale.SECONDS + 1),
            dict(event, usage=dict(event["usage"], output_tokens=scale.OUTPUT + 1)),
            dict(event, usage=dict(event["usage"], input_tokens=scale.TOTAL)),
        ]:
            with self.assertRaises(ValueError):
                review.audit([tampered], 1)
        with self.assertRaises(ValueError):
            review.audit([event, event], 1)

    def test_deadline_only(self):
        event = dict(
            id=1,
            turn=1,
            batch=1,
            response={},
            changed=[],
            error="",
            seconds=scale.SECONDS + 1,
            usage=dict(input_tokens=5, output_tokens=12, cached_input_tokens=2),
        )
        with self.assertRaises(ValueError):
            review.audit([event], 1)
        self.assertEqual(review.audit([event], 1, "overtime")["admitted"], 12)
        late = dict(event, error="Budget exceeded")
        self.assertEqual(review.audit([late], 1)["admitted"], 0)
        with self.assertRaises(ValueError):
            review.audit(
                [dict(event, usage=dict(event["usage"], output_tokens=scale.OUTPUT + 1))], 1, "overtime"
            )

    def test_branches(self):
        import random

        order = [1, 2, 3, 4]
        random.Random(512).shuffle(order)
        rows = [
            dict(
                id=i,
                batch=1,
                error="" if i == order[0] else "Alternative",
                changed=["ink"] if i == order[0] else [],
                response={"put": [dict(id="ink", z=1, shapes=[[1, i, 10, 10, 3]])]},
            )
            for i in order
        ]
        vote = dict(id=5, batch=2, response=dict(to=[1]), order=order)
        options = review.branches(rows + [vote], True)
        self.assertEqual(len(options), 4)
        self.assertEqual(options["thumbnail1"][0]["id"], order[0])
        with self.assertRaises(ValueError):
            review.branches(rows + [dict(vote, response=dict(to=[2]))], True)

    def test_choice_isolated(self):
        rows = [
            dict(
                id=i,
                error="Alternative",
                response={"put": [dict(id="koi", z=2, shapes=[[1, i, 15, 15, 9]])]},
            )
            for i in (2, 3)
        ]
        canvas = {}
        for invalid in ({"to": [0]}, {"to": [True]}, {"to": [1, 2]}, {"to": [1], "drop": ["koi"]}):
            with self.assertRaises(ValueError):
                scale.choose(rows, [2, 3], dict(id=5, error="", response=invalid), canvas)
        self.assertEqual(canvas, {})
        choice = dict(id=5, error="", response=dict(to=[2]))
        self.assertEqual(scale.choose(rows, [2, 3], choice, canvas), 1)
        self.assertEqual(canvas["koi"]["shapes"][0][1], 3)
        self.assertEqual(rows[0]["error"], "Alternative")
        self.assertNotIn("changed", rows[0])

    def test_overlapping_writes(self):
        canvas, board = {}, []

        def entry(i):
            return dict(id=i, response={"put": [dict(id="koi", z=20, shapes=[[1, i, 5, 5, 4]])]})

        scale.apply(entry(1), canvas, {}, board)
        stale = entry(2)
        scale.apply(stale, canvas, {}, board)
        self.assertEqual(stale["error"], "Stale layer koi")
        self.assertEqual(canvas["koi"]["shapes"][0][1], 1)


if __name__ == "__main__":
    main()
