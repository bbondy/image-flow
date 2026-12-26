# The cactus test

Two artists offered locations for a saguaro. We required 79% of the
trail's ink to remain visible. The original is 83.13% visible.

| West alone · 80.63% | East alone · 79.96% |
| --- | --- |
| ![West](west.png) | ![East](east.png) |
| **Together · 77.46%** | **After two reviews · 83.13%** |
| ![Two cacti in the trail](both.png) | ![Both clear of the route](settled.png) |

The solver rejected the pair. [Moving the eastern cactus](threshold.png)
passed the threshold but left the western cactus on the trail. The second
review records a placement objection from visual inspection. Both reviewer
policies are scripted. The threshold measures area and cannot establish
that the trail is passable.

Open [index.html](index.html) locally to drag between versions.
[Review transcript](review.json) · [Reproduce with `python3 -m benchmarks.switchbacks`](../../switchbacks.py)
