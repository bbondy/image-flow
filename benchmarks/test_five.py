"""No model calls. Verify five-way variation, anonymous ordering and selection."""

from pathlib import Path
from tempfile import TemporaryDirectory
from unittest.mock import patch
from unittest import TestCase, main
from benchmarks import five, five_review


class Five(TestCase):
    def ballots(self, ranks):
        return [
            dict(id=i, order=order, rank=row)
            for i, (order, row) in enumerate(zip(five.orders(1), ranks), 1)
        ]

    def test_balanced(self):
        for stage in range(1, 5):
            orders = five.orders(stage)
            for col in zip(*orders):
                self.assertEqual(sorted(col), list(five.FIVE))
            self.assertEqual(len({tuple(row) for row in orders}), 5)

    def test_tie_break(self):
        ballots = self.ballots(
            [[1, 2, 3, 4, 5], [1, 2, 3, 4, 5], [2, 3, 4, 5, 1], [2, 3, 4, 5, 1], [3, 2, 4, 5, 1]]
        )
        self.assertEqual(five.tally(ballots, 1)["winner"], 2)
        tied = self.ballots(five.orders(1))
        self.assertEqual(five.tally(tied, 1)["winner"], five.orders(101)[0][0])

    def test_plurality(self):
        rows = [[1, 2, 3, 4, 5]] * 3 + [[2, 3, 4, 5, 1]] * 2
        self.assertEqual(five.tally(self.ballots(rows), 1)["winner"], 1)
        for invalid in (rows[1:], rows[:-1] + [[1, 1, 3, 4, 5]], rows[:-1] + [[True, 2, 3, 4, 5]]):
            with self.assertRaises(ValueError):
                five.tally(self.ballots(invalid), 1)

    def test_solo_reference(self):
        stage = dict(name="Composition", usage=dict(output_tokens=10))
        solo = dict(
            brief="A fox",
            rounds=[
                dict(
                    stage,
                    changed=["ink"],
                    response={"put": [dict(id="ink", z=0, shapes=[[1, 1, 20, 20, 10]])]},
                )
            ],
        )
        team = dict(brief="A fox", rounds=[dict(stage, proposals=[stage] * 5, ballots=[stage] * 5)])
        with TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / "input.json"
            five_review.commons.save(path, solo)
            for wrong in (dict(team, brief="A wolf"), dict(team, rounds=[])):
                with self.assertRaises(ValueError):
                    five_review.replay_solo(path, wrong, root)
            result = five_review.replay_solo(path, team, root)
            self.assertEqual(result["soloTokens"], 10)
            self.assertEqual(result["teamTokens"], 110)
            self.assertEqual((root / "solo.png").read_bytes(), (root / "solo-1.png").read_bytes())
            solo["rounds"][0]["changed"] = []
            five_review.commons.save(path, solo)
            with self.assertRaises(ValueError):
                five_review.replay_solo(path, team, root)

    def test_artist_repairs_without_changing_the_base(self):
        bad = dict(thread="a", response={"put": [dict(id="sky", z=0, shapes=[[1, 1, 0, 0, 3000]])]})
        good = dict(thread="a", response={"put": [dict(id="sky", z=0, shapes=[[1, 1, 0, 0, 30]])]})
        replies = [(reply, {"output_tokens": 7}, 0) for reply in (bad, good)]
        base = {}
        with patch.object(five.scale, "ask", side_effect=replies) as ask:
            _, row = five.paint("paint", "draw", [], None, base, "test")
        self.assertIs(ask.call_args.args[3], bad)
        self.assertEqual(row["usage"]["output_tokens"], 14)
        self.assertEqual(row["changed"], ["sky"])
        self.assertEqual(base, {})

    def test_resume_malformed_turn(self):
        usage = dict(input_tokens=50, cached_input_tokens=0, output_tokens=10)
        with TemporaryDirectory() as tmp, patch.object(five.atelier, "WORK", Path(tmp)):
            meta = dict(thread="a", prompt="edit", usage=usage)
            five_review.commons.save(Path(tmp) / "draw.meta", meta)
            with patch.object(five.atelier, "ask", side_effect=AssertionError("unexpected live call")):
                reply, used, _ = five.scale.ask("draw", "edit", [], None, float("inf"))
                self.assertEqual(reply["error"], "Invalid JSON")
                self.assertEqual(used, usage)
                with self.assertRaises(ValueError):
                    five.scale.ask("draw", "new brief", [], None, float("inf"))

    def test_record(self):
        ballots = self.ballots(five.orders(1))
        row = dict(
            name="Composition",
            proposals=[dict(id=i) for i in five.FIVE],
            plan=dict(directions=list("abcde")),
            ballots=ballots,
            score=five.tally(ballots, 1),
        )
        five_review.validate(1, row)
        for invalid in (
            dict(plan=dict(directions=list("aabcd"))),
            dict(score={"winner": 7}),
            dict(ballots=ballots[:4] + ballots[:1]),
        ):
            with self.assertRaises(ValueError):
                five_review.validate(1, dict(row, **invalid))


if __name__ == "__main__":
    main()
