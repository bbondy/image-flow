# The last sky ferry, after review

Open [index.html](index.html) locally to choose a print before revealing
its authors. The review desk lets you drag across any proposed edit,
including the ones the curator rejected.

| 30 artists, one director and seven specialists | One artist |
| --- | --- |
| [![The team's sky ferry](crew.png)](crew.png) | [![The solo artist's sky ferry](solo.png)](solo.png) |

## What changed

The layout architect chose the horizon, points of contact and light
direction. Sixteen artists received finished shapes from other artists
through 20 connections. The body came before the tail in the drawing
schedule and after it in the final print.

Five reviewers independently edited the same first print. The curator
saw the original and five separate renders, then selected a compatible
set. The same reviewers returned for a second round with the revised
print and the curator's feedback.

| Reviewer | Round one | Round two |
| --- | --- | --- |
| Continuity editor | **Accepted** · attach sail to mast | Hand and lantern |
| Art critic | Lantern made the arm too long | **Accepted** · bent arm and open lantern handle |
| Lighting artist | **Accepted** · reflect the sails and hull | Hand and lantern |
| Detail scout | Paper boat crowded the water | Hand and lantern |
| Composition editor | **Accepted** · separate clouds from tail | Hand and lantern |

The curator flagged the hand as the next priority. All five reviewers
then removed the same four shapes on layer 30. Each proposed a different
replacement. The curator could only keep one. A useful next test would
give one specialist that task and leave the other four free to look
elsewhere.

## Run conditions

| Side | Elapsed | Input tokens | Cached input | Output tokens | Selected shapes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Team | 7m 04s | 841,243 | 466,701 | 26,012 | 512 |
| Solo | 11m 49s | 255,231 | 166,497 | 30,309 | 715 |

Both sides drew from scratch using the same brief, five primitives,
16 colors and two review rounds. The solo artist saw its own render
and could revise any number of layers. The team reviewers each had a
specific role and were asked for one focused edit. In the first round
the solo artist edited 14 layers. The team's accepted changes touched
two. This difference in instructions limits what we can conclude about
team size.

We requested 480 shapes in the first print. The team delivered 472 and
the solo artist 509. We kept both drafts. The final limit was 720 shapes.
Both sides had a 36,000 output token target, with no requirement to
spend it all. Input totals include cached tokens. Counts include
rejected proposals and count resumed threads once.

Elapsed time covers each side's first request through its own selection
among three renders. Both started together. Up to three team artists or
reviewers worked at once. Team time includes a brief restart before the
second review when the CLI rejected a flag on resumed sessions.

## How to replay

After [building image-flow](../../../docs/build.md), run from the repository root.

```sh
python3 -m benchmarks.atelier --projects build/ferry-review
```

Use a new directory. The [runner](../../atelier.py) rebuilds two
editable projects with their selected revisions, verifies them against
the chosen renders and writes a local gallery. The [recorded drawings](drawings.json)
contain the brief, plans, shape lists, proposed edits, decisions and
usage. Offline replay needs no model access.

Add `--live` with a fresh directory to run 49 Codex turns. This sends
the brief, drawing data and rendered previews to the signed-in Codex
CLI. The solo artist, five reviewers and curator each resume their own
thread. The drawing sessions use isolated read-only working directories.
