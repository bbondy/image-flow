# Planning a shared drawing

Ask for a layout against a project version before painting. Each agent offers
one or more positions in order of preference. The planner can give a second
choice to one agent so both get space.

```sh
bin=./build/bin/image_flow
"$bin" new --width 120 --height 60 --out build/team.iflow
"$bin" team --project build/team.iflow --json - <<'JSON'
{"action":"plan","offers":[
  {"id":"tree","author":"ada","size":[40,50],"positions":[[0,0],[60,0]]},
  {"id":"gate","author":"lee","size":[50,50],"positions":[[0,0]]}
]}
JSON
```

The reply lists accepted IDs, offsets, zero-based preference ranks, rejected
IDs and the project version. Use that version as `edit --expect` for the next
write. A plan neither reserves nor paints. Re-plan after a stale write.

* Give variants the same `slot` to select at most one. Supply an external
  `score` (0–100, default 0) for each variant. The planner prefers more
  filled slots, then higher total scores, then lower total ranks. It keeps
  the best 128 partial layouts, so it can miss a global optimum.
* Rectangles on the same `plane` (default `front`) cannot overlap. Planes
  are labels for negotiation only. Use layer order to control rendering.
* Other authors' live reservations block placement. To protect existing
  artwork too, pass `"avoid":["@tree"]` for its rendered bounding box.
* Use up to 64 offers, each with a unique ID and 1–16 in-bounds positions.
  MCP exposes the same request through the `team` tool.

## Relationships and owners

Use ordinary operations in a shared edit or a standalone script.

```sh
"$bin" edit --project build/team.iflow --author ada \
  --op 'add-layer id=sun' --op 'add-layer id=shadow' \
  --op 'assign path=@shadow agent=lee role=lighting' \
  --op 'link path=@shadow source=@sun factor=-1,0 light=-0.005' \
  --op 'set-layer path=@sun offset=12,10'
"$bin" team --project build/team.iflow
```

The shadow moves 12 pixels left and loses 0.05 opacity. Links remember
the pose when created. Each axis follows the source's change in offset
plus matrix translation, multiplied by the corresponding `factor` (default
`1,1`). The target's offset is controlled until `unlink path=@shadow`.
For lighting, `light` multiplies the change in source y and `opacity`
multiplies the change in source opacity. Their sum adjusts the original
target opacity, clamped to 0–1. Both default to zero.

Links use local coordinates, including during keyframes. They chain across
layers. Cycles and dangling references fail the edit. Remove links and
assignments before deleting their nodes. `assign` records responsibility,
independent of creator or write access. Reassign with another `assign` or use
`unassign path=@shadow`. Rules travel with the layer tree in IFLOW v6 and later. Inspect rules with `info --json`.

## Visibility and repairs

Try moving the moon in [Lantern Bay](../samples/lantern-bay.json). The
reflection follows it horizontally. When a boat blocks too much light,
the solver moves the moon 42 pixels left to keep 2,396 of 2,662 pixels.

```sh
"$bin" ops --width 900 --height 540 --ops-json samples/lantern-bay.json --out build/bay.iflow
"$bin" edit --project build/bay.iflow --author ada \
  --op 'link path=@a23 source=@a01 factor=1,0' \
  --op 'protect path=@a23 minimum=0.9 mode=repair axis=x distance=64' \
  --op 'set-layer path=@a01 offset=268,17'
```

Protect a top-level layer with translation only. Visibility is the fraction
of masked alpha remaining after canvas clipping and foreground occlusion.
An empty or hidden layer scores zero. Check the `visibility`, `repairs` and
`tasks` in the edit reply. Use `team` to recheck outstanding tasks later.
Remove a rule with `unprotect path=@a23`.

* `strict` (default) rejects an edit below the minimum.
* `report` allows the edit and returns a task for the assigned agent or
  the layer creator. Tasks disappear when the violation clears.
* `repair` tries the nearest integer offsets along x or y on the upstream
  driver, negative direction first, up to `distance` (1–1024, default 64).
  Repairs run once in selector order. Any remaining violations become
  tasks. Strict rules still apply to the final result.

Checks run at edit boundaries and each output frame. A task is data for a
worker. The CLI never starts a model or executes instructions in a project.

## Trace a pixel

```sh
echo '{"action":"trace","point":[306,380]}' | "$bin" team --project build/bay.iflow --json -
```

The reply includes final RGBA, top-first layer hits, creators, owners and
upstream links. For each hit, `changes_without` reports whether hiding that
layer changes the final color. An occluded layer or two identical fills can
produce false. The `changes` array compares actual parent and child pixels
on the current branch, including selective undos. It lists each changing
revision's author, full batch and repairs. The unit of attribution is a
revision. A copied project without history can still report current
dependencies but has no earlier changes to compare.

## Run workers

[tools/ensemble.py](../tools/ensemble.py) is a Python host for the CLI. Run
from the repo root after `make`. Each callback can be a different model,
a local drawing function or a queue client. It receives data and returns
data. This example lets ten workers compete for two slots.

```python
from tools.ensemble import parallel, combine, dispatch

def propose(i):
    return dict(id=f"tree{i}", author=f"bot{i}", role="trees",
                slot=f"grove{i%2}", score=i, size=[12,20],
                positions=[[20+40*(i%2),10]],
                shapes=[["rect",[80,40,20],5,8,2,12],
                        ["circle",[10,100+i*10,60],6,6,5]])

project = "build/team.iflow"
result = combine(project, parallel(range(10), propose))
print(result["plan"])
```

Use `dispatch(project, {"bot8": handle_task}, avoid=["@tree9"])` to send
outstanding tasks to registered owners. A callback can decline with
`None` or return `size`, `positions` and compact `shapes` as above. Accepted
replacements retain the original ID, move to the front and replace the tile's
pixels. Linked followers need a decision about their driver and are skipped.
Inspect `remaining` after each round. Workers run three at a time by default.

Both helpers preflight the batch, then publish a revision per winner with
a version check. If a concurrent edit or reservation interrupts the sequence,
earlier published revisions remain. Fetch the current state before retrying.

## Observe and preview

Send JSON to `image_flow team --project build/team.iflow --json -` or the MCP
`team` tool. Each example is a separate request.

```json
{"action":"presence","author":"lee","intent":"checking the shadows","ttl":120}
{"action":"observe","after":0}
{"action":"preview","author":"lee","ops":[{"action":"set-layer","path":"@sun","offset":[20,5]}]}
{"action":"signal","author":"weather","signal":{"kind":"storm","level":12}}
```

* Presence expires in 1–86400 seconds. An empty intent clears it. It makes
  no revision and grants no exclusive rights.
* Observe returns peers, active branch events, the document tree, rules,
  tasks, overlaps and available space. Pass the last **head** as `after`.
  On `reset`, that head is outside the branch. Rebuild from the snapshot.
  Optional `region` and `hide` apply only to space discovery. Reservations
  count as occupied. Signals are ordinary authored history entries with a
  JSON payload up to 8192 bytes. They carry data, never executable commands.
* Preview runs links, repairs, strict checks and reservations without
  publishing. Compare `before.visibility` with `visibility`, inspect the
  node changes (JSON Patch), pixel count and bounds under `impact`. Use
  the same author and ops with the returned **version** as `edit --expect`.
  File access and output operations are unavailable during preview.

## Attach objects

```sh
"$bin" edit --project build/team.iflow --author lee \
  --op 'add-layer id=label width=12 height=6' \
  --op 'attach path=@label source=@sun at=0.5,0 anchor=0.5,1 gap=0,-3'
```

This puts the label's bottom center three canvas pixels above the sun's
top center. `at` is a point on the source and `anchor` a point on the follower.
Both default to the center, with (0,0) at top left and (1,1) at bottom right
of the layer. The optional gap defaults to zero. Resizing or transforming
either layer or its ancestors recomputes alignment, rounded to integer
offsets in the follower's parent. An attachment replaces the follower's
previous link. Use `unlink` to release it.

## Shared decisions and techniques

Use `team --project scene.iflow --json -` or MCP `team`. Read `status` for
the current version, active `knowledge` and measured `checks`. Replace an
entry by reusing its ID, or send kind `retire` with the same ID and a reason.
Each write needs the current version as `expect`. Read `observe` for authors,
reasons and prior versions. Keep the project's history directory with it.
Standalone exports and copies without history lose this memory.

```json
{"action":"remember","author":"ada","expect":0,"memory":{
  "id":"keep-trail","kind":"decision","why":"Keep the route legible at dusk.",
  "check":{"type":"visibility","path":"@trail","minimum":0.85}}}
```

Leave out `check` for advice. Checked decisions must pass when added and
after each shared edit, including previews and selective undo. Visibility
uses the same measure as `protect`. [Cocodona decisions](../samples/cocodona-memory.json)
show the other checks. `absent` tests an exact ID. `avoid_rgb` measures the
alpha-weighted fraction of source ink in an inclusive RGB box before masks
or blending. These checks cannot recognize a runner drawn under a different
ID or decide whether a color looks natural. They apply to the session,
not standalone `ops` scripts.

```json
{"action":"remember","author":"lee","expect":1,"memory":{
  "kind":"technique","id":"lamp","why":"Warm light on a dark wall",
  "limits":"Needs 12 by 12 pixels","parameters":{"ink":[255,215,120],"x":6},
  "shapes":[["circle","$ink","$x",6,3]]}}
```

Send `{"action":"recall","id":"lamp","path":"@wall","parameters":{"x":10}}`.
The result includes the attributed source and an `ops` block for preview
or edit. Parameters replace whole values only. Remember an improved version
under the same ID to change future uses. Existing drawings stay as drawn.

## Test and publish a joint edit

```json
{"action":"merge","expect":7,"parts":[
  {"author":"ada","why":"Extend the grove","ops":[
    {"action":"set-layer","path":"@trees","offset":[20,0]}]},
  {"author":"lee","why":"Keep the path clear","ops":[
    {"action":"set-layer","path":"@trail","offset":[50,0]}]}
]}
```

The default is a dry run. Inspect `individual`, then `ok` and the combined
impact. When only the combination fails, `conflict.only_together` is true.
`conflict.parts` gives zero-based indices after dropping edits that did not
affect the failure in one backwards pass. This is one witness, potentially
among several. A successful joint edit with a failing solo trial sets
`requires_joint_edit`. Check the individual errors to distinguish missing
dependencies from visual conflicts. The renderer checks explicit rules
and decisions, so subjective clashes still need review.

Send the same parts with `apply:true` and the preview's `expect` version
to commit once. Check `applied` even on a successful CLI exit. A rejected
trial leaves history untouched. Parts run in array order, use stable
selectors and cannot access files. Each contributor must be allowed to
change the combined footprint under active reservations. History and
pixel traces include operation ranges and reasons. Undoing any contributor
removes the entire joint revision. Default limit 12 parts. Set
`analyze:false` for up to 128 parts without solo and subset trials.

## Peer review and preventive edits

[The cactus test](../benchmarks/runs/switchbacks/) uses
[`negotiate`](../tools/council.py) to review two ranked sets of placements.
Each policy sees the same isolated round, including the joint preview
and previous objections. Return `None` for consent or `(part_index, reason)`
to ask for the artist's next approved alternative. If only a renderer
check objects, the last contributor with a fallback in the conflicting
subset retries. An exhausted veto ends the session without painting.
With `publish=True` each review becomes a signal, including failed rounds.
Only a unanimous, passing combination is published as a joint edit. Supply
`expect` and re-observe on stale versions. These are trusted local callbacks,
not authenticated votes.

Run `python3 -m tools.habitat --project scene.iflow --author keeper --lookout`
to test four nearby positions for a layer assigned to keeper within five
percentage points of a visibility decision. The worker commits only a
measured improvement that preserves peer visibility decisions and passes
its usual task checks. Add `--watch` for continued monitoring.

## Inspect a collaboration offline

```sh
python3 -m tools.exhibit build/team.iflow build/review.html
```

Open the HTML in Brave or another browser with gzip decompression streams.
Scrub the current branch, pick an object and follow its edits. **Changes**
compares browser-rendered frames. Layer history lists operations that
name the selected ID. For indirect changes from linked objects, use
`team trace` on the affected pixel. Flattened SVG fallbacks lack individual
click targets. The file embeds snapshots, author names, signals and
decisions from the branch. Review it before sharing.
