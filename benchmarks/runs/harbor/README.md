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
