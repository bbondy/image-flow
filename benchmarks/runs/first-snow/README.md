# First Snow

[Download the blind gallery](index.html) and open it locally. Choose a draft
at each stage, then reveal the five assignments and every ballot. The gallery
shuffles the letters when opened. Your choices stay in that browser tab.

![An airborne red fox and a mouse meet over a snowflake under the aurora](final.png)

## What the coordinator changed

One coordinator examined the winning image at each step and wrote a common
constraint plus five different visual directions. The same five artists
worked in parallel on copies of the winning canvas. Five other agents ranked
the five new renders independently, without artist names or the coordinator’s
assignments. All eleven roles used distinct Codex CLI sessions.

| Round | Variation | Selected direction | First choices |
|---|---|---|---:|
| Composition | Camera angle, subject size and action | Headfirst plunge toward a burrow | 5/5 |
| Lead character | Anatomy, pose, expression and coat | Heavy winter coat with turquoise rim light | 3/5 |
| Setting | Tundra, birch grove, spruce forest, mountains or frozen lake | Tundra under a sweeping aurora | 4/5 |
| Story and finish | Berry, leaf, mouse family, snowflake or escape | A single snowflake between two noses | 5/5 |

All 20 drawings and 20 ballots counted. The 44 calls, including the four
coordinator turns, used 45,081 output tokens in about 5 minutes 49 seconds.
Each round promoted one proposal. No extra drawing followed the last vote.
This was one illustration and one panel of model voters.

## Replay the votes

The [public record](record.json) contains the directions, editable shape data,
presentation orders, ballot rankings, reasons and token usage. From the
repository root, use a new output directory.

```sh
make
python3 -m benchmarks.five_review benchmarks/runs/first-snow/record.json build/snow --project
build/bin/image_flow serve --project build/snow/studio.iflow --collaborate
```

The replay checks all four results and compares each published revision with
its winning preview. Keep the project and its history directory together.
See [the workspace guide](../../../docs/workspace.md#coordinate-five-artists-and-five-voters)
to run a new brief or use the jury protocol directly.
