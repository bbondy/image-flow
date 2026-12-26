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
