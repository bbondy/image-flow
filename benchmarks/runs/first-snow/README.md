# First Snow

[Download the blind gallery](index.html) and open it locally. Choose a draft
at each stage, then reveal the five assignments and every ballot. The gallery
shuffles the letters when opened. Your choices stay in that browser tab.

## Solo vs. team

Open **Solo vs. team** in the gallery to compare the two prints at any of the
four stages. Pick A or B and reveal the artists. Each print keeps the same
letter as you switch stages.

| One artist | Five artists, one coordinator and five voters |
|---|---|
| [![A fox leaps toward a field mouse holding a berry](solo.png)](solo.png) | [![A fox and a mouse meet over a snowflake](final.png)](final.png) |
| 7,586 output tokens · 3 min 23 s | 45,081 output tokens · 5 min 49 s |

The solo artist started from a blank canvas in a separate session and saw
only its own work. Both runs used the same brief, tools, palette, dimensions
and per-artist token targets at each stage. The team total includes proposals
that lost, coordination and ballots. These are two individual runs with
different overall budgets. The solo print was never entered in the team's votes.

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
site=benchmarks/runs/first-snow
python3 -m benchmarks.five_review "$site/record.json" build/snow --solo "$site/solo.json" --project
build/bin/image_flow serve --project build/snow/studio.iflow --collaborate
```

The replay checks all four results and compares each published revision with
its winning preview. Keep the project and its history directory together.
See [the workspace guide](../../../docs/workspace.md#coordinate-five-artists-and-five-voters)
to run a new brief or use the jury protocol directly.

The [solo record](solo.json) replays into `build/snow/solo.iflow`.
To draw a new solo print, run `python3 -m benchmarks.five_solo build/new-solo --live`.
This starts a signed-in Codex CLI session and consumes model usage. Pass the
new directory to `--solo` instead of the recorded file. If using a custom
`--brief`, supply the same file to both drawing commands.

Run `python3 -m benchmarks.snow_mixer build/mixer` and open
`build/mixer/index.html` to compare the solo print against any of 125
combinations of the team's fox, setting and ending on the winning layout.
