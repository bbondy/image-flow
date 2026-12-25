# Shared projects

Start from any existing IFLOW project, or create one.

```sh
bin=./build/bin/image_flow
"$bin" new --width 600 --height 450 --out build/village.iflow
"$bin" edit --project build/village.iflow --author ada \
  --op 'add-layer id=roof' \
  --op 'draw-path path=@roof d="M40 140 L140 50 L240 140 Z" fill=176,65,44'
"$bin" edit --project build/village.iflow --author lee \
  --op 'add-layer id=walls' \
  --op 'draw-fill-rect path=@walls x=55 y=140 width=170 height=120 rgba=240,219,165,255'
```

Each `edit` locks the project, reads the latest state and publishes one revision
for the whole batch. Failed batches leave the current project unchanged. Use
`--ops-json -`, `--ops-file`, `--stdin` or repeated `--op`. A batch cannot contain
`frame`, `keyframe` or `emit`. Use `ops` for those, saving to a separate file.

Multiple processes on the same machine can edit independently. Give each agent
its own IDs. The editor serializes writes in lock order. Two edits to the same
property apply in that order. To reject an edit based on stale state, pass
`--expect N` using the `version` from `history` or MCP `info`. On conflict, inspect
the project again before retrying. Use a local filesystem that supports `flock`.

Each revision records the author, time and operations. Numeric selectors become
stable IDs when the batch runs. `info --json` reports each node’s `creator`.
Renames and moves preserve that credit. Duplicates belong to the copying agent.
Merged groups credit the importer and preserve the creators of their children.
Unattributed layers use `initial`. Author names are self-reported.

The JSON response includes `feedback.changed_pixels`, canvas-space `bounds`
and paths to three PNG thumbnails (`before`, `after`, `diff`). Pink marks changed
pixels, including erasures. Renaming a layer can produce zero changed pixels.

## Reserve space

```sh
bin=./build/bin/image_flow
p=build/village.iflow
"$bin" inspect --in "$p" --spatial --point 140,80
"$bin" reserve --project "$p" --author ada --region 260,40,160,200 --ttl 300
"$bin" reserve --project "$p"
"$bin" reserve --project "$p" --author ada --release 1
```

Use the returned claim ID for `--release`. The rectangle is `x,y,width,height`.
Claims last 300 seconds by default, up to 86400. Pass the same `--author` on
edits. A foreign claim blocks overlapping claims, edits and history navigation
that change covered pixels, including visible layers behind other artwork.
Hidden layers are checked when shown. Release all claims before resizing.
Reservations expire independently of project history.

## History

```sh
bin=./build/bin/image_flow
p=build/village.iflow
"$bin" history --project "$p"
"$bin" history --project "$p" --undo
"$bin" history --project "$p" --redo
"$bin" history --project "$p" --branch build/alternate.iflow --at 1
"$bin" history --project "$p" --animate build/replay.gif --delay-cs 25
```

`head` indexes the current revision. Revision 0 is the original project.
`version` increases on every edit, undo, redo and checkout. Editing after undo
keeps both branches. Use `--checkout N` to switch, including when redo has
multiple choices. `--branch` copies a snapshot to a new independent file.
Replay follows the current branch from the original snapshot, one frame per revision.

To remove one author’s edits on the current branch, run
`image_flow history --project build/village.iflow --undo-author ada --author lee`.
This appends a revision. A normal `--undo` restores the previous state.
The editor replays other agents’ operations using stable IDs. If a later edit
depends on a removed node, the command reports the conflicting revision and
leaves the project unchanged. Replay also stops on legacy operations without
stable targets and operations needing external files. A merge at the end of
a batch can reuse its recorded subtree without the source file.

Opening a session with `edit`, `history` or an MCP project tool creates
`<project>.history/`. It stores an initial snapshot, compressed binary changes,
previews and a full checkpoint every ten edits along a branch. Older full
snapshots remain readable. Move or back up this directory with the
project to keep its history. Once tracked, use `edit` for writes. If another tool
changes the project outside history, copy the changed file to a new name to
start fresh. Use `--branch` to extract any revision from an intact project.

## Merge independent projects

```sh
./build/bin/image_flow edit --project build/village.iflow --author lee \
  --op 'merge-project file=build/alternate.iflow id=second offset=270,0 scale=0.8'
```

This adds the source stack as one group, preserving layer order, masks and
transforms. Descendants get fresh IDs. An existing `@second` causes the batch
to fail. Inspect the new selectors with `info --json`. Merge adds all source
layers, including backgrounds. It does not reconcile two edits to a common layer.
