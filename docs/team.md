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
`unassign path=@shadow`. Rules travel with the layer tree in IFLOW v6.
Projects without rules still write v5. Inspect rules with `info --json`.
