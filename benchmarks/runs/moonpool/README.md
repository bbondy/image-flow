# Moonpool

[Open the blind gallery](index.html) by downloading the HTML file and opening it
in a browser. It works offline. Try **Finals** before revealing any identities.
You can choose a favorite, read the ballots and scrub through the artists’ edits.
[Rebuild the editable projects](../../../docs/benchmarks.md#moonpool) to promote
a different sketch or draft and keep working on it.

## What happened

**One shared draft and a small team won this trial.** The editor assigned
three separate parts and reviewed the assembled drawing. That print earned
10 of 14 first places. The five-agent open studio and the team that explored
rough sketches earned two each.

![Two koi circle a broken moon reflection, with lilies and a small frog](handoff.png)

**Explore early when the composition is still open.** Four color roughs used
3,811 output tokens. Their editor chose an off-center moon and a dark koi
swimming across its reflection. Three independent attempts to finish the
same detailed opening used 16,319 tokens and all placed a fish on either side
of the moon. In a separate comparison all eight ballots preferred the editor’s
refinement to any of those three attempts.

| Four sketches first | Three complete alternatives first |
|---|---|
| ![An oversized moon lights a dark koi from behind](sketch.png) | ![Two koi face across the moon and a frog sits on a pad](explore.png) |

**One artist could also finish the brief.** The last response brought the
solo total to 25,365 output tokens in 1,373 seconds. The response crossed
the 24,000-token cap, so it appears only in [the full solo print](full.png)
and a separate seven-way comparison. The complete solo drawing and the assigned-layer team split the
14 first places evenly. Solo had a slightly better mean rank (1.50 versus
1.64). The team finished in 8 minutes 43 seconds. Solo took 22 minutes
53 seconds. On this brief, the clearest benefit of the team was speed.

![The full solo print with two koi, lilies, glints and a frog](full.png)

## Same brief, different ways of working

Every print starts from the same text and a fixed set of drawing primitives
and colors. The artists chose the geometry. The task was to draw koi circling
a moon reflection, water lilies, ripples and a small discovery in a night pond.
No example art was provided.

* **Open studio** started with a blank canvas in each group. One artist opened
  each print. Then up to three artists saw the same snapshot and public messages
  per batch. They could edit anyone’s work. Solo and five artists had up to four
  turns each. Twenty artists had two each. A hundred artists had one each.
* **Assigned layers** reused the solo opening. A new editor directed three
  artists, one per fish and one for plants and the hidden frog. The editor
  finished the combined print.
* **Complete alternatives** reused the same opening. Three artists each
  developed a private, complete solution. The editor picked draft 2 anonymously
  and refined the connection between the right fish’s body and tail.
* **Sketches first** began with four independent color roughs on blank paper.
  An editor picked sketch 1, then assigned all four artists parts of that
  composition. The editor saw the combined result before the finishing pass.

## Results

The timed open studio panel ranked five, twenty, one hundred and solo in that
order on all eight ballots. Eight further ballots preferred assigned layers to
the timed solo drawing from the same opening. The third solo response arrived
at 879 seconds. The timed print therefore shows only its first two edits.
The continuation reused the late response and the same artist session.
The Finals panel used this continuation in place of timed solo.

| Print | Firsts / 14 | Mean rank | Output in budget | Input | Last in budget (s) | Shapes |
|---|---:|---:|---:|---:|---:|---:|
| [Five, assigned layers](handoff.png) | 10 | 1.29 | 23,190 | 117,969 | 523 | 702 |
| [Five, open studio](5.png) | 2 | 2.29 | 23,142 | 584,908 | 369 | 869 |
| [Five, sketches first](sketch.png) | 2 | 3.36 | 23,304 | 171,252 | 455 | 630 |
| [Five, complete alternatives](explore.png) | 0 | 4.14 | 23,672 | 100,860 | 542 | 406 |
| [Twenty, open studio](20.png) | 0 | 4.21 | 23,306 | 947,975 | 380 | 920 |
| [One hundred, open studio](100.png) | 0 | 5.86 | 22,993 | 2,140,658 | 517 | 1,116 |
| [Solo with extra time](overtime.png) | 0 | 6.86 | 16,340 | 134,929 | 879 | 414 |
| [Solo at 12 minutes](1.png) | — | — | 10,045 | 71,837 | 549 | 249 |

Lower rank is better. Input includes cached tokens and any late replies.
Output includes public notes, rejected edits and discarded drafts within the
limits. Each timed run had ceilings of 720 seconds, 24,000 generated tokens and
3,000,000 total tokens including input. All runs count the cost of their own
opening. The two forks each debit the same 264 seconds and 4,831 output tokens
for the shared draft. The solo continuation lifts only the deadline. Timing
can include scheduling and service latency. These are admission limits.
A request already in flight can finish later and consume more resources.

## How to interpret the votes

Each ballot came from a fresh Codex CLI session. Jurors received numbered
images and the brief. The harness rotated and reversed image order so that
each entry appeared equally often in each position. The sketch panel stressed
composition and potential. Review costs are separate from drawing budgets.

These results cover one subject and one drawing per workflow. Model preferences
can be correlated. The artist count, turns per artist, prompt context, time
spent, number of proposals and editing strategy all vary. The experiment
does not establish an optimal team size or predict human preferences.

The [public record](record.json) includes edits, timings, token counts, rejected
attempts and ballot order. The [harness](../../scale_review.py) verifies
session identity at capture and recomputes the prints and rankings offline.
