# The harbor

100 Codex artists chose what to build on a blank island. Every one chose
a cistern. On day four, 100 fresh sessions saw three original blueprints
and the storm brief. 99 chose orchards. Plot 98 chose a workshop.

![The harbor on the last night](night.png)

The [two sets of blueprints](artists.json) came from 200 ephemeral Codex CLI
calls with no shared conversation. The [prompt](../../harbor_artists.py)
fixed the plots, palette, eight uses and architectural vocabulary. Advice
went to the following plot in a ring. The new crew saw original designs,
not the intervening simulation, inventory or pixels. This makes the handoff
a test of limited public information. It does not isolate the effect of the
storm from the effect of feedback.

[Local policies](../../harbor.py) run between those decisions. Each hour,
plots produce inventory and consume a surplus good from a different
neighbor if available. On days two and five through seven, a plot can
spend two units to switch away from a duplicated service. A seeded shuffle
orders updates, so later plots see earlier commitments. Day three floods
the lowest 40 plots. Day five introduces a new lighting brief.
[The printmaker](../../harbor_print.py) supplies scenery, layout and
architecture. It maps choices to shapes and publishes each day as one
joint image-flow edit. The artists didn't draw the individual pixels.
Day counts are simulated. There is no ongoing model access in a replay.

## Replay offline

From the repository root after `make`, choose a fresh output directory.

```sh
python3 -m benchmarks.harbor --out build/port --render
```

Find daily JSON, PNG and SVG snapshots plus a layered `city.iflow` with
history there. Interrupt and run the same command to resume. A completed
checkpoint does no work. For seven elapsed days, use a separate directory
and add `--hour-seconds 3600`. Keep that process running. It catches up
on a wake or restart. Use `--seed` to change local update order.

To collect new blueprints, `python3 -m benchmarks.harbor_artists --live
--out build/new-artists.json` needs a signed-in Codex CLI and can make
200 calls. Replies are cached in `build/harbor-artists`. The replay uses
the checked-in file unless replaced.

For one new rendered day per minute, use `--day-seconds 60`. The clock
uses elapsed time since the first checkpoint. Changing the speed on a
restart can immediately advance several days.

[Watch the two-minute replay](week.gif). Rebuild with
`python3 -m benchmarks.harbor_movie build/port`. Each frame replaces ten
plots in drawing order. The seven daily commits are atomic. Intermediate
frames illustrate the changes, not individual model call timestamps.

## A separate 30-plot trial

Which coordination methods keep a street from filling up with a single
service? We counted distinct uses out of eight, the largest count for
any one use, and adjacent repeats on a ring.

| Method | Uses | Largest count | Adjacent repeats |
| --- | ---: | ---: | ---: |
| One Codex session plans all plots | 8 | 7 | 1 |
| 30 independent sessions | 3 | 25 | 26 |
| Public counts refreshed every three plots | 8 | 5 | 13 |
| Left neighbor's advice on independent choices | 5 | 16 | 17 |
| Local negotiation over the reviewed alternatives | 8 | 5 | 1 |
| Fresh sessions given the negotiated plan | 7 | 16 | 10 |

One planner matched negotiation on variety and adjacent repeats with
far fewer calls. Counts restored variety but left clusters of identical
neighbors. The replacement crew kept just 11 of 30 assignments.

The [121 replies](choices.json) came from one Codex CLI run per choice
except the single planner. Each multi-agent call supplied three ranked
options. The negotiation step used those options without further model
calls. It penalized each existing use by one and each matching neighbor
by two, making up to three passes. That directly favors the measured
outcomes. These are descriptive results from one trial with different
context and call budgets. We did not score beauty.

Run `python3 -m benchmarks.harbor_compare` to recompute the [scores and
switches](scores.json). [Prompts and scoring](../../harbor_compare.py).
The optional `--live` flag collects new replies on a cache miss and
overwrites the trial files.

## Explore the layers

Open [index.html](index.html) locally in Brave. Select day four and plot
98 to read the workshop proposal and the orchard advice it declined.
Click another building to follow its history. The strips below the town
compare the six coordination methods. Rebuild the bundled inspector
with `python3 -m benchmarks.harbor_exhibit build/port`.

## Same blueprints, different towns

[Drag between the two final renders](seeds.html) locally. We repeated
the simulation using `--seed 38 --day-seconds 60`. The seed affects turn
order and tie breaks. It changed the final use of **58 of 100 plots**.
Both runs supplied all eight services. Total exchanges were 10,904 and
10,914. These runs reuse the same Codex replies. The variation comes
from the local policies.
