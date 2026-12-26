# The copper strait

Open [index.html](index.html) locally to drag between the seven towns
and inspect a worker's four cactus proposals.

| First choices | After publishing plans |
| --- | --- |
| ![First choices](blind.png) | ![Public plans](blind_studio.png) |

We reused the [recorded Codex offers](../harbor/choices.json) for 30
plots. Each artist chose among its three options. Plot order follows the
upper row from left to right, returns along the lower row, then closes the
loop. Counts below include the last pair. The scenery and drawing rules
stay fixed. The solo planner chose directly from all eight roles.

| Offers | Method | Distinct uses | Adjacent repeats | Most common use, count |
| --- | --- | ---: | ---: | ---: |
| Original | First choices | 3 | 26 | 25 |
| Original | Public plans | 6 | 2 | 7 |
| Original | Three negotiation rounds | 6 | 1 | 6 |
| After peer advice | First choices | 5 | 17 | 16 |
| After peer advice | Public plans | 7 | 2 | 6 |
| After peer advice | Three negotiation rounds | 8 | 1 | 5 |
| All roles | Solo planner | 8 | 1 | 7 |

The original offers never included homes or mills. All 100 shuffled
orders filled the six available uses. Peer advice expanded the available
set to eight, including a single offer for a shrine. With those offers,
94 of 100 orders filled all eight. A one-pass decision can spend the
only offer for a scarce service on a common one.

## What changed

* Each artist had the same style and its first choice as a specialty.
  Each service had a soft target of four. In plot order, each artist
  [ranked options](../../../docs/studio.md#choosing-work-and-reviewing-alternatives)
  and published its intent before anyone drew. The renderer then delivered
  all 30 layers and the scenery in one shared revision.
* The [earlier negotiation policy](../../harbor_compare.py) could revise
  earlier choices. Both policies penalize adjacent repeats directly.
  The comparison measures coordination, not aesthetic quality.
* The [order trials](streets.js) ran the same ranking in memory with
  shuffle seeds 0–99. The default order was also run against real project
  history and checked against the in-memory result. These trials reuse
  the same offers. They are not 100 independent model runs. They do not
  isolate the effects of reputation or contracts.

## The cactus test

The worker ran the [same initial proposal](../switchbacks/west.png) as
the earlier demo. Instead of a scripted objection to one location, it
rendered each position with and without the cactus. The first position
left 80.6% of trail ink visible but obscured 37.9% of flag ink.
The second obscured the trail. The final two passed. The [right bank](choice3.png)
won because it moved the contrast center closer to the middle of the
poster. That preference is configurable. [Critic votes and measurements](cactus.js).

## Reproduce offline

After `make`, run from the repository root. Omit `--projects` to use
temporary project storage. Otherwise choose new folder names.

```sh
python3 -m benchmarks.studio --projects build/towns
python3 -m benchmarks.studio --cactus --projects build/desert
build/bin/image_flow team --project build/towns/blind_studio.iflow --json - <<'JSON'
{"action":"studio"}
JSON
```
