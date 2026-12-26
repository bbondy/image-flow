# The Firefly Express · 59 specialists and a director

[![Directed print](specialists.png)](specialists.png)

Open [index.html](index.html) locally. **Highlight changes** marks the
pixels that changed in the browser. **Compare at 24k tokens** switches
the first print in the comparison to the last complete batch within
the earlier budget.

## Who did what

The director chose the order, assignments and suggested token counts
in four waves. Each specialist got one turn. Up to three worked from
the same snapshot at a time. Each later batch saw all prior public
notes, the rendered print and the editable layers. The director reviewed
each wave and had the final edit.

* **Turn 16, geometry.** One artist changed four existing layers by
  shortening the stripe across the wheels and adjusting the tires.
* **Turn 31, challenging conventions.** The artist widened the zigzag
  river into a pool beneath the main arch.
* **Turn 45, tangencies.** The artist trimmed steam that crossed the
  rail and added supports beneath the domes and whistle.

The last two specialists recommended stopping. The director removed
three stray accents crossing the coupling rod. All 58 edits were accepted.
Only five turns changed an existing layer. In the [30-peer run](../commons/),
nobody edited another artist’s layers.

## Same brief, different budgets

| Run | Time | Output tokens | Input tokens | Of which cached | Shapes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Solo | 8m 19s | 23,910 | 91,000 | 46,647 | 964 |
| 30 peers | 5m 25s | 22,312 | 2,464,679 | 1,368,041 | 1,039 |
| Director + first 45 | 8m 12s | 22,768 | 1,052,683 | 386,542 | 748 |
| Director + all 59 | 10m 35s | 28,259 | 1,641,526 | 586,647 | 882 |

The earlier prints used the same brief, dimensions, palette and five
primitives. The new run included four planning calls in its totals and
ran until every artist had a turn. The [45-artist snapshot](checkpoint.png) comes from
that same run. The artists knew more turns were coming. Each workflow
produced one print, so the comparison cannot establish a general winner.

## Rebuild

After [building image-flow](../../../docs/build.md), run this from the
repository root with a new output directory.

```sh
python3 -m benchmarks.specialists --projects build/directed-print
```

The [runner](../../specialists.py) reads the [recorded edits](record.json),
rebuilds the editable project with named revisions, checks the final PNG
and creates an offline gallery. Add `--live` in a new directory to send the
brief, public notes, snapshots and artwork to the signed-in Codex CLI
for 64 calls across 60 sessions.
