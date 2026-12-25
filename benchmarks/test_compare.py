"""Offline checks for the model benchmark. Run after make in the Pillow environment."""
from pathlib import Path
import tempfile
import unittest

import compare


class Comparison(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.folder = Path(tmp.name)

    def test_rescore(self):
        saved = Path(__file__).parent / "runs" / "muse-glimmer"
        report = compare.score(saved, self.folder)
        self.assertEqual(len(report["tasks"]), 9)
        for summary in report["summary"].values():
            self.assertEqual(summary["valid"], 3)
            self.assertGreater(summary["mean"], .95)

    def test_only_literal_shapes(self):
        path = self.folder / "file.png"
        for answer in ("import os", "draw.polygon([], fill=print(1))",
                       "draw.rectangle([1,2,3,4], fill=(0,0,0))\nexit()",
                       "draw.rectangle([1,2,3,99999], fill=(0,0,0))"):
            with self.assertRaises(ValueError):
                compare.draw_python(answer, path)
        with self.assertRaises(ValueError):
            compare.draw_svg('<svg width="96" height="96"><rect onload="alert()"/></svg>', path)
        with self.assertRaises(ValueError):
            compare.draw_iflow("badge", '[{"action":"add-layer","id":"badge"},'
                               '{"action":"draw-fill-circle","path":"@badge","radius":999999,'
                               '"cx":1,"cy":1,"rgba":[0,0,0,255]}]', path)
        self.assertFalse(path.exists())


if __name__ == "__main__":
    unittest.main()
