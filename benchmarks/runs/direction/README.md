# The last sky ferry

Open [index.html](index.html) locally to pick a print before revealing
the artists. The order changes on reload. No votes leave the page.

| 30 artists and one director | One artist |
| --- | --- |
| [![Whale over an alpine lake with a telescope on the shore](crew.png)](crew.png) | [![Whale carrying a clocktower past a bright moon](solo.png)](solo.png) |
| 693 shapes, 7,792 polygon vertices | 593 shapes, 2,819 polygon vertices |
| 9m 13s, 40,467 output tokens | 6m 11s, 16,055 output tokens |
| 381,090 input tokens including 229,888 cached | 10,607 input tokens including 7,296 cached |

The team drew a more intricate mountain skyline and a second village
across the lake. The solo print has a more legible clocktower and a
stronger silhouette at small sizes. Vertex counts measure geometry.
One pair with unequal budgets can't establish a general preference.

## Where the drawings meet

After revealing the artists, select team layer 17 and click **Layer +
shared outlines**. The tail artist saw the finished body on layer 18.
The body was drawn first and painted second. **Next handoff** shows
the throat pleats against the same body. Follow layers 22 to 24 to see
how the promenade supports the roofs and the roofs support the lights.

The director proposed a composition and 30 subjects with footprints.
For this run the coordinator manually chose the drawing order, 19
connections and a shared location hint for the tail and mouth.
Each artist got one pitch, the overall layout and any requested shapes
in canvas coordinates. They worked in isolated Codex sessions, three
at once. 29 accepted their pitch and one reinterpreted it. The host
recorded the pitches, claims and deliveries when assembling the project.

The solo artist planned and drew the full scene in one Codex response.
Both sides got the same brief, palette, canvas, five primitives and a
request for 30 layers with up to 720 shapes. The solo artist supplied
31 layers. One team artist supplied 25 shapes against a request for 24.
All shapes were retained. Neither side saw the other print or received
a retouching pass.

Team time adds the director's 72 seconds to the eight minutes of artist
batches. It excludes manual planning between them and local rendering.
The solo session overlapped the team run. The extra detail could reflect
more tokens, the shared geometry or both.

## Replay

After [building image-flow](../../../docs/build.md), run from the repository root.

```sh
python3 -m benchmarks.direction --projects build/ferry
```

Use a new directory. This rebuilds both editable projects, their history,
SVGs, PNGs and a local gallery from [the recorded drawings](drawings.json).
It needs no network or model calls.

To request 32 new Codex sessions, add `--live` and choose another directory.
The [runner](../../direction.py) asks a fresh director to specify the
connections. The [scheduler](../../../docs/studio.md#share-the-geometry-where-layers-meet)
rejects missing references or cycles before starting the artists.
