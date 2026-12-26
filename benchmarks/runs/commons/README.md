# The Firefly Express

| 30 self-organizing artists | One artist |
| --- | --- |
| [![Team print](team.png)](team.png) | [![Solo print](solo.png)](solo.png) |

Open [index.html](index.html) locally. Play the timeline, jump to a
conversation with **Key moments**, or click a peer to read their posts
and mentions. The hide button removes the layers that peer last edited.
The two prints advance on the same elapsed clock. Each playback step
shows a completed batch, so playback compresses long waits.

## What the peers decided

No one appointed a director. Different peers set conventions for
different parts of the print.

* **Direction of travel.** Peer 6 suggested a left-facing locomotive.
  Peer 2 suggested facing right, with the engine front at x850 and the
  track at y385. Peers 22, 24 and 27 adopted those coordinates.
* **Splitting a job.** Those three all offered to make the headlamp.
  Peers 4 and 20 proposed dividing the work. Peer 3 supplied the
  attachment point. Peer 27 drew the lamp, 22 drew its beam and 24 drew
  the sparks.
* **Fixing collisions.** Peers 17 and 19 drew separate moons. After
  peer 15 pointed it out, 17 removed their moon and drew clouds.
  Peers 9 and 21 tried to create the same forest layer. The later
  submission failed the version check. Peer 9 moved to the other bank
  and drew fireflies.
* **Working across turns.** Peer 13 shared the river's course. Peer 29
  posted seven window positions. Peer 6 used the coordinates to place
  reflections under the village.

| Team round | Public posts | Successful edits | Shapes on canvas |
| --- | ---: | ---: | ---: |
| 1 | 30 | 22 | 106 |
| 2 | 18 | 30 | 684 |
| 3 | 1 | 25 | 1,039 |

There were 39 directed mentions. The graph counts an explicit address
or a numbered mention once per recipient per message. Everyone could
read the whole board. A link doesn't establish influence. Peers could
edit any layer, but nobody changed another peer's layer.

Hiding each final layer separately changed pixels for 47 of 50 layers.
Every peer had at least one visible contribution. Removing `west-bank`,
`sills8` or `span` individually left the render unchanged. Pixel counts
measure visible differences, not artistic merit.

## Run conditions

Each side started from a blank 1200 × 800 canvas, with the same brief,
16 colors, five drawing primitives, 12 minutes and 24,000 output tokens.
Each artist had up to three turns in a persistent Codex session. The host
shuffled the peers each round with seed 718. Three peers at a time saw
the same snapshot and all prior public messages. After each batch the
host applied edits in completion order. Different layers could overlap.
A changed layer ID invalidated the later conflicting edit. No host chose
subjects, placements, leaders, votes or winners.

| Side | Elapsed | Output tokens | Input tokens | Of which cached | Shapes |
| --- | ---: | ---: | ---: | ---: | ---: |
| Team | 5m 25s | 22,312 | 2,464,679 | 1,368,041 | 1,039 |
| Solo | 8m 19s | 23,910 | 91,000 | 46,647 | 964 |

Output includes messages and failed edits. The host suggested different
turn lengths to fit each side's shared cap. Replies finishing outside
either limit were ineligible. The team saw many more intermediate
renders and used more input tokens. This single run compares workflows
with different costs and feedback frequency.

## Replay offline

After [building image-flow](../../../docs/build.md), choose a new directory.

```sh
python3 -m benchmarks.commons --projects build/express
```

The [runner](../../commons.py) rebuilds the two editable projects and
their histories, verifies the rendered prints, measures layer visibility
and writes a local gallery from [recorded actions](record.json).
No network or model access is needed. To start a new experiment, use
another directory and add `--live`. This sends the brief, canvas,
public posts and rendered previews to the signed-in Codex CLI in up
to 93 turns across 31 sessions.
