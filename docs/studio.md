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
