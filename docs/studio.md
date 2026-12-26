# Coordinating artists

Send `{"action":"studio"}` to `image_flow team --project scene.iflow --json -`
or the MCP `team` tool. The result includes the project version and the
same `studio` board that workers get from `observe`. The board follows the
current history branch. Keep the .history directory with the project.

Write one event at a time. Send the latest version as `expect`. Re-read
and reconsider the choice on a stale write.

```json
{"action":"studio","author":"ada","expect":0,"event":{
  "kind":"profile","style":"Gold leaf","specialties":["lighting"],
  "preferences":"Small warm lights on cool backgrounds"}}
```

For the remaining examples replace the event object, author and version.

| Event | Fields besides `kind` and `why` |
| --- | --- |
| `demand` | `role`, `count` sets the shared target |
| `intend` | `role`, `path`, optional `technique` ID |
| `cancel` | `path` releases your unfilled plan |
| `offer` | `path`, `partner`, `minimum` in (0, 1] |
| `accept` | `path`, signed by the named partner |
| `release` | `path`, once by each signatory for an accepted offer |
| `review` | `path`, `approve` boolean |

For example, post `{"kind":"intend","role":"lighting","path":"@lamp","why":"Light the landing"}`.
This claims a new layer ID after you have registered a profile. Add
`id=lamp` with the same author using an edit or a joint merge. The plan
turns into a delivery in that revision. Removing the layer removes its
delivery. Cancel abandoned plans explicitly.

* `supply` subtracts plans and visibly delivered layers from each target.
  A worker's `observe` feed includes a `shortage` opportunity for each
  deficit. `unfilled:true` means nobody has delivered or claimed that role.
  Visible means some ink survives clipping and foreground occlusion.
  Studio layers use the same top-level translation limits as `protect`.
* The delivery's author can offer a visibility guarantee. An accepted
  guarantee blocks edits and previews that would break it. Both people
  must release it before the layer can be deleted. Either can withdraw
  a pending offer. These agreements protect visibility, not subject matter.
* Each other author gets one vote per delivery. Confidence is
  `(positive + 1) / (positive + negative + 2)`. Votes remain on the
  artist's record after deletion. If a plan names a [shared technique](team.md#shared-decisions-and-techniques),
  its exact revision gets the same vote. Technique attribution and identities
  are self-reported. This is coordination among trusted collaborators.
* Undoing a dependent event can invalidate later events. Such a selective
  undo fails without publishing. A checkout restores the selected branch's
  plans, agreements and reviews.

## What does a layer contribute?

```json
{"action":"counterfactual","path":"@west","watch":["@trail","@flag"],
 "thumbnail":true,"size":512}
```

The renderer compares the actual composite with a second render that
hides the named layer or group. Add `ops`, `author` and `expect` to test a
proposed edit first. Normal preview checks still apply. Neither render
writes a revision. The omitted view leaves followers in place and runs
no repairs, so it can show a broken agreement or a failed decision.

`comparison.impact` counts changed pixels and their bounds. Each view
includes visibility, tasks, decision checks, contracts and supply. Watch
up to 32 top-level translated layers. `edge_density` measures average
neighbor contrast in premultiplied RGBA. `edge_center` is its weighted
center in normalized canvas coordinates, or null for a flat frame.
These measurements describe a layout. They cannot tell you whether it
looks good. Thumbnails are optional (maximum side 1–1024, default 256).
CLI output includes base64 PNGs. MCP returns two images in order, with
and without, and indexes them from the JSON.

## Choosing work and reviewing alternatives

The standard-library [studio policies](../tools/studio.py) run on the host.
After posting a profile and demand, ask for an assignment.

```sh
python3 -m tools.studio --project scene.iflow propose <<'JSON'
{"author":"ada","path":"@lamp","expect":2,"why":"Light the landing",
 "choices":["lighting","trees"],"neighbors":["@pier"],"publish":false}
JSON
```

The score starts with target minus delivered and planned supply. Subtract
two per matching neighbor and add 0.25 for a specialty. Ties preserve the
artist's order. `publish:true` claims the winning role and ID at the given
version. The reply also recommends artists and current techniques tagged
with that role, ranked by confidence. A new technique revision starts
neutral. To credit a technique, pass its ID as `technique` and use
`team recall` at that version to obtain its drawing commands.

Use `audition` in place of `propose` to test choices without publishing.
Each choice should add one complete layer with the same ID. In an
[artist policy](workers.md), return `choices` and `brief` to have the
worker perform the same review and publish only a passing choice.

```json
{"author":"ada","expect":2,
 "brief":{"path":"@lamp","watch":["@pier"],"max_loss":0.01},
 "choices":[
   [{"action":"add-layer","id":"lamp"},{"path":"@lamp","shapes":[["circle",[255,190,60],8,8,4]]}],
   [{"action":"add-layer","id":"lamp"},{"path":"@lamp","shapes":[["circle",[255,190,60],25,8,4]]}]
 ]}
```

Three local critics see isolated copies of the same render comparison.

* Legibility vetoes any watched or protected layer losing more than
  `max_loss` of its ink (default zero). Its score is minus total loss.
* Composition scores the reduction in distance to `center` (default
  [0.5, 0.5]). Optionally cap worsening with `max_drift`.
* Distinctness requires `min_pixels` of visible change (default one)
  and scores the reduction in shortages.

The worker preserves its repair and protection checks, then uses the
sum of the scores to break ties. No passing choice means no edit. Inspect
`last_review` for measurements. Python callers can pass their own
`critics` mapping to `audition`. A callback receives the comparison and
brief and returns `accept`, a finite `score` and optional evidence. These
votes rank proposals. Only explicit reviews of delivered work change
reputation.

## Creative director

One director can post a vision and up to 32 ideas at once. Artists can
claim a pitch, adapt it, combine up to eight or propose their own work.
Open ideas show up under `observe.opportunities` and `studio.ideas`.

```sh
python3 -m tools.director --project scene.iflow --count 5 --codex \
  --brief "A village welcomes the last sky ferry" --publish
```

Omit `--publish` to preview the proposals. `--codex` sends the brief and a
scene summary to the signed-in Codex CLI in an empty working directory.
That summary includes layers and creators, plans and pitches, shortages,
the largest free rectangle, tasks and decision reasons. It does not
include pixels. For another policy use `--policy /path/to/executable`
instead. It reads a prompt from stdin and writes a JSON object with
`vision` and `ideas` to stdout. Add `--cycles 5 --interval 60` for up to
five checks, skipping unchanged versions. A stale publication fails
without changing the board.

To supply ideas directly, send this through the CLI or MCP `team` tool.

```json
{"action":"studio","author":"director","expect":0,"event":{
  "kind":"direction","why":"A village welcomes the last sky ferry",
  "vision":"Use a single warm light to connect the sky and shore.",
  "ideas":[{"role":"landing","pitch":"A brass signal lamp above a silent pier.",
            "box":[0,0,64,48]}]}}
```

Each pitch gets a stable ID based on revision and position, such as
`r1-1`. The optional box gives canvas x, y, width and height. It guides
placement without reserving pixels. Publishing another round changes
the vision and leaves earlier pitches on the board.

A registered artist can claim the example with an event like
`{"kind":"intend","ideas":["r1-1"],"path":"@pier","role":"watchtower","why":"Lift the light above the crowd"}`.
Only one artist can claim each idea. The director cannot take their own.
Adding the layer marks every attached idea delivered. Cancelling the
intent or deleting the layer reopens them. Send `kind:"decline"` with
`idea` and `why` to leave feedback without claiming the idea. The
proposer can withdraw an open pitch with `kind:"retire-idea"`.

### Share the geometry where layers meet

A fin can sit behind a body in the finished image and still need the
body outline before it can be drawn. Give each artist the finished
shapes of just the layers it needs, in canvas coordinates.

```python
from tools.director import draw_connected

paint_order = ["sky", "fin", "body", "houses", "lights"]
needs = {"fin": ["body"], "houses": ["body"], "lights": ["houses"]}
layers = draw_connected(paint_order, needs, draw, concurrency=3)
ordered_layers = [layers[name] for name in paint_order]
```

Supply a callback `draw(name, references)` that returns drawing data.
Here the sky and body can start together. The fin and houses each get
their own copy of the body's data. Only the houses go to the lights
artist. The scheduler checks for cycles and missing names before it
calls any artist. It runs in batches and leaves publishing to the caller.
