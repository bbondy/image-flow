# Working together on one drawing

A workspace lives beside the drawing in its `.iflow.history` directory. Keep the two together.
Undo, redo and checkout restore the board as well as the artwork. Board-only revisions point
to the previous image. They have no PNG feedback files. Use the current build to open histories
with these revisions. Selective undo fails if the remaining events depend on a removed event.

## Open a working example

From the repository root, choose a new output directory.

```sh
make
python3 -m benchmarks.gyre --projects build/koi
build/bin/image_flow serve --project build/koi/gyre.iflow --collaborate
```

Open the printed address. Preview the lily proposal, click a fish to trace the pixel,
and select a nearby primitive to anchor a comment. Reviewers can approve, ask for
changes or reject with a reason. Select approved cards and **Preview together**
before **Publish**. Selection order is paint order. Activity includes individual
contributors to joint revisions. The agent filter still shows the entire joint change.

The default viewer is read-only. The local `--collaborate` option lets anyone using
that viewer act as `human`. It stays on loopback. The live view caches recent composites
and repaints changed rectangles on consecutive full-resolution updates. History,
visibility overrides and skipped revisions use full previews. To render an exact tile
on its own, use `inspect --in project.iflow --region 10,20,40,50 --tile --thumbnail tile.png`.

## Use the CLI or MCP

Send one object to the MCP `team` tool or to `image_flow team --project FILE --json -`.
Use `{"action":"workspace","work":{"kind":"help"}}` to list actions.
Read `board` for the latest `version` and `head`. Every write needs an `author` and
`expect` matching the current version. On a stale write, re-read before deciding
whether the same action still makes sense. Board events advance the version too.

Here is a complete session with two artists. Each line after the initial edit uses
the version returned by the preceding write.

```sh
bin=build/bin/image_flow
p=build/fin.iflow
"$bin" new --width 120 --height 80 --out "$p"
"$bin" edit --project "$p" --author ada --ops-json - <<'JSON'
[{"action":"add-layer","id":"fin"},
 {"action":"draw-fill-ellipse","path":"@fin","sid":"spot","cx":60,"cy":40,"rx":23,"ry":10,"rgba":[237,111,54]}]
JSON
work() { "$bin" team --project "$p" --json -; }
work <<'JSON'
{"action":"workspace","author":"lee","expect":1,"work":{"kind":"propose","id":"ink","why":"Narrow the marking","ops":[{"action":"modify-shape","path":"@fin","sid":"spot","set":{"rx":18}}]}}
JSON
work <<'JSON'
{"action":"workspace","author":"ada","expect":2,"work":{"kind":"review","id":"ink","decision":"approved","why":"Leaves a clear edge"}}
JSON
work <<'JSON'
{"action":"workspace","author":"ada","expect":3,"work":{"kind":"publish","ids":["ink"]}}
JSON
```

### Address shapes and objects

Use `sid` on retained paths, rectangles, circles, ellipses, lines, polygons and
Bézier curves. IDs are unique within a layer. Omit one to let Image Flow assign it.
Old unnamed drawing commands have numeric selectors. Inspect them with `focus`.
Use `modify-shape` with a `set` object containing parameters of the original action,
or `delete-shape` with just `path` and `sid`. Use RGBA alpha to change a fill's opacity.
The renderer validates and replays the layer, preserving masks, stacking, creator and
last editor. Changing the primitive type requires a replacement. A background fill
resets the drawing. Direct pixel operations, effects and drawings over the 1 MiB
retention limit can leave raster-only layers. Imported SVGs use `set-svg`.

The remaining examples show the inner `work` object.

```json
{"kind":"object","id":"school","name":"Spiral of koi","paths":["@shoal"],"watch":["@shade"]}
```

```json
{"kind":"focus","object":"school","region":[398,30,36,20],"thumbnail":true,"size":512}
```

A semantic object names a set of layers and its dependencies. Focus accepts a
`path`, `object` or `region`, and optionally a single `sid`. Coordinates are in canvas
pixels. A region includes nearby layers and filters primitives by conservative bounds.
A shape can be nearby but hidden. Use `team trace` for exact pixel history.
The response includes matching reviews from earlier drafts, discussions, tasks,
studio direction, creator profiles, links, shared techniques and relevant decisions.
The CLI returns base64 PNGs. MCP replaces each PNG with its image block index.

### Negotiate a change

| Kind | Fields and behavior |
| --- | --- |
| `propose` | Use a new `id`, `why`, `ops`, and optional `watch` input paths. Use stable selectors and name new layers. |
| `proof` | Pass ordered `ids` for 1–12 proposals. This dry run renders against the current drawing, including unapproved drafts. |
| `alternatives` | Supply 2–12 proposal `ids`. Returns one preview per ID in order, all against the same canvas. Works even when the drafts compete for the same shape. |
| `choose` | Supply the compared `ids`, winning `id` and `why`. Approves the winner and rejects the other selected drafts in one undoable review. |
| `review` | A different author supplies `id`, `why` and `decision` of `approved`, `changes` or `rejected`. |
| `revise` | The original author resubmits the full proposal with its ID. Every new draft needs fresh approval. |
| `publish` | Supply ordered `ids`. The renderer checks the approved drafts together and publishes one joint revision. Check `applied`. |
| `board` | Set `detail:true` to include operations and previous drafts. |

Proposing, revising and proofing return before, after and difference PNGs.
Publication reruns reservation, link, repair, studio and decision checks. An old
proposal can still land after independent changes. An intervening edit to the same
target, watched input, ancestor pose, linked driver or overlapping change bounds can
require revision. Different named primitives on one layer can proceed independently.
Bounds are conservative. A proposal with no visible impact can still change metadata.
The reviewer judges artistic compatibility. A joint publication is one undo unit.

### Explore alternatives in parallel

Give artists the same starting point and a different question to answer. For
example, ask one to simplify the silhouette and another to exaggerate the pose.
Have both submit proposals. In the live viewer, select the cards and press
**Compare alternatives**. Use **Compare pending drafts** to include all pending
proposals at once. The viewer shuffles the drafts and hides their authors
until you reveal them. Choose a draft, explain the decision, then **Publish** when
ready. Only the winner stays selected. Rejected drafts remain available for
inspection or revision. If you want to combine compatible edits, use **Preview
together**.

The equivalent CLI and MCP work objects are below. Use the version returned by
the comparison for the choice. A reviewer must be independent of every selected
draft. All must still be pending or approved. Publication runs its usual checks.

```json
{"kind":"alternatives","ids":["quiet","sweep"]}
```
```json
{"kind":"choose","ids":["quiet","sweep"],"id":"sweep","why":"The silhouette reads clearly at small sizes."}
```
```json
{"kind":"publish","ids":["sweep"]}
```

To launch parallel local workers, put a list like this in `directions.json`.

```json
[
  {"id":"quiet","author":"ada","direction":"Simplify the silhouette."},
  {"id":"sweep","author":"lee","direction":"Exaggerate the curve of the tail."}
]
```

```sh
python3 -m tools.workspace --project build/koi/gyre.iflow --author coordinator \
  --path @shoal --thumbnail --policy /absolute/path/to/artist --explore directions.json
```

The trusted executable receives the same focus snapshot plus its own
`alternative` object. Each invocation has 120 seconds to return
`{"kind":"propose","why":"…","ops":[…]}` with an optional `watch` list.
The host uses the manifest's IDs and authors. All workers finish before submission
starts. Drafts enter the board one at a time using version checks. A stale or
invalid submission stops the run and leaves any earlier proposals available.
The command prints a comparison. Review and publication are separate steps.

### Coordinate five artists and five voters

[First Snow](../benchmarks/runs/first-snow/) uses the same eleven sessions
throughout a drawing. At each round the coordinator looks at the last winner,
identifies what to preserve and gives five artists five different visual
directions. All five work from that same starting point. Five other agents
rank the anonymous renders independently. Each draft appears exactly once in
each display position across the five ballots. The coordinator gets no vote.

To run it on a new illustration, put the brief in a plain text file. Use a
new directory for each run. The live step launches signed-in Codex CLI sessions
and consumes model usage. It saves private session data beneath the run
directory. The replay step is offline and exports an editable project, a
self-contained gallery and a public record without session IDs.

```sh
make
python3 -m benchmarks.five build/my-run --live --brief my-illustration.txt
python3 -m benchmarks.five_review build/my-run build/my-gallery --project
build/bin/image_flow serve --project build/my-gallery/studio.iflow --collaborate
```

Omit `--brief` for the fox illustration. The four rounds cover composition,
lead character, setting and final storytelling. Each round selects one complete
proposal, including all of its layers. No one adds an unreviewed finishing pass.

For other clients, the CLI, MCP and HTTP gateway also support the following
workspace actions. Start with five pending proposals from five different
authors. The coordinator supplies a new jury ID, the five proposal IDs in
tie-break order and five distinct voter names. All eleven names must differ.

```json
{"kind":"jury","id":"pose","ids":["leap","turn","dive","reach","twist"],"voters":["a","b","c","d","e"]}
```

Render with `alternatives` and give each voter only the five images in its
assigned order. Translate the ranking back to proposal IDs. Each voter submits
one ballot under its own author name. Read the updated board version before
submitting each ballot.

```json
{"kind":"vote","id":"pose","rank":["turn","reach","leap","twist","dive"],"why":"The lifted shoulder makes the turn easy to read."}
```

Open juries show a count on the board. The fifth ballot reveals the rankings
and reasons, approves the winner and rejects the rest in one revision.
Most first choices wins. Break a tie by lower rank sum, then by the original
order in `ids`. Read `workspace.juries.pose.winner` and publish that ID.
A revised proposal or intervening drawing edit makes the jury stale.
Start a new jury after checking the new renders. The gateway reserves jury
creation for directors and voting for designated critics or directors.
Local author names are cooperative identities. Board visibility does not
protect ballots from readers of the underlying project history.

### Delegate, subscribe and discover work

| Kind | Fields |
| --- | --- |
| `group` | New `id`, `lead`, `members` and optional existing `parent` group. |
| `task` | New `id` and `title`. Optional `criteria`, `priority` (0–100), `path`, `sid`, `parent` task, `group`, prerequisite IDs in `needs`, input paths in `watch`. |
| `claim` | Task `id` and optional `ttl` in seconds, 1–86400, default 300. Claim again to renew. |
| `delegate` | The creator of an open task or its current owner sends the task `id` to another artist with `to`. |
| `escalate` | Route `id` to the group lead, then the parent lead. |
| `submit`, `complete`, `reopen` | Submit owned work for review, mark reviewed work done or reopen by `id`. All children must finish before their parent. |
| `comment` | `thread`, `body`, optional `mentions` array and anchors `path`, `sid`, `point` or `region`. |
| `subscribe` | Replace this author's `paths` and `threads` lists. |
| `inbox` | Supply the last **head** in `after`. On `reset`, refresh from the current branch. |
| `discover` | Inspect optional `object` or `path`. Return open tasks by priority, visibility failures and layers whose removal changes no pixels. |
| `budget`, `spend` | Set limits or charge nonnegative integer `amounts` for `tokens`, `seconds`, `renders` or `revisions`. |

A changed watched input reopens submitted and completed tasks and blocks their
dependents. The `path` anchor identifies the work itself. Use `watch` for inputs
whose edits should invalidate it. Expired claims return to the board.

The workspace charges one render per submitted draft and one revision per
publication. Report token and time use with `spend`. Limits apply to the active
branch. These are cooperative quotas. Proof reads, direct edits, model-provider
billing and other processes are outside their scope.

For a live cursor, send the existing presence action with a point and optional box.

```json
{"action":"presence","author":"lee","intent":"Checking a shadow","point":[392,189],"region":[392,189,75,33],"ttl":60}
```

### Run a worker

```sh
python3 -m tools.workspace --project build/koi/gyre.iflow --author lee --path @shoal --region 398 30 36 20
python3 -m tools.workspace --project build/koi/gyre.iflow --author critic --triage
python3 -m tools.workspace --project build/koi/gyre.iflow --author lee --path @shoal --thread Markings --watch
```

The first command prints focused JSON. Triage creates tasks for measured issues
and skips duplicate outstanding findings. Watch replaces the author's subscription,
then waits for relevant changes without locking the project. Add `--thumbnail` for a
crop or `--policy /absolute/path` for a trusted executable. It receives focused JSON
and messages on stdin and returns a single inner work object or null to wait.
It may propose, revise, review, comment, create or claim a task, submit or escalate.
A stale decision causes a fresh observation in watch mode. Treat project data as
untrusted input. The host chooses the executable. No model or system service is installed.

### Connect other machines

Use `serve --project FILE --access accounts.json --port 8081` for a separate
agent API. The accounts file maps long random bearer tokens to objects with
`author` and `role`. Keep it outside the repository and restrict its file permissions.
Generate a local test account in a new file with the following command.

```sh
python3 - <<'PY'
import json, os, secrets
with os.fdopen(os.open("build/accounts.json", os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600), "w") as f:
    json.dump({secrets.token_urlsafe(32): {"author":"lee","role":"artist"}}, f)
PY
```

Send JSON to `POST /api` with `Authorization: Bearer TOKEN` and
`Content-Type: application/json`. The body contains `work` and optional `expect`.
Identity comes from the token. Inbox accepts `wait` up to 25 seconds. API clients
can also use `work.kind` of `trace` or `presence`. Set `IFLOW_TOKEN` for
`python3 -m tools.workspace --url https://HOST:8081/api --path @shoal --watch`.

Observers can read. Artists and critics can discuss, claim and submit tasks.
Artists can propose and delegate. Critics can review proposals and complete tasks.
Directors have all of these abilities plus publishing, group setup and budget limits.
The API serves no viewer or arbitrary CLI commands. Non-loopback listeners require
`--bind ADDRESS --cert CERT.pem --key KEY.pem` with `--access`. Use trusted peers.
Access controls cover this endpoint only. Local CLI, MCP and filesystem users
retain full project access.
