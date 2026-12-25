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
