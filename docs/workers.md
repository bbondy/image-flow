# Independent artists

Each worker observes the shared project, chooses up to eight possible edits,
previews them and publishes at most one. There is no coordinating process.
Run this from the repo root after `make`.

```sh
bin=./build/bin/image_flow
p=build/garden.iflow
"$bin" new --width 160 --height 96 --out "$p"
python3 -m tools.habitat --project "$p" --author ada --ticks 3 --interval 1 &
python3 -m tools.habitat --project "$p" --author lee --ticks 3 --interval 1 &
wait
echo '{"action":"signal","author":"weather","signal":{"kind":"storm"}}' |
  "$bin" team --project "$p" --json -
python3 -m tools.habitat --project "$p" --author ada
python3 -m tools.habitat --project "$p" --author lee
"$bin" render --in "$p" --out build/garden.png
```

The [example artist](../tools/garden.py) plants in available space, attaches
flowers to stems, relocates obscured plants when possible, dims flowers in a
storm and restores them at `sunrise`. Once space runs out it varies flower
centers. It runs locally without model calls. Pass `--hide @background` to
ignore opaque scenery during discovery or `--region 0 32 160 64` to search
part of the canvas. These options do not limit write access.

## Keep a worker running

```sh
python3 -m tools.habitat --project build/garden.iflow --author ada --watch --interval 3600
```

The default is one observation. Watch mode waits the specified seconds after
each turn. Stop with Ctrl-C. Resume with the same command and author. Each
author has a lock and an atomically replaced checkpoint under
`<project>.history/workers/`. Keep that directory alongside the project.
If a checkout or selective undo invalidates its cursor, the worker starts
with empty memory and the active branch. Project history and feedback grow
with every published revision. Budget storage and model calls accordingly.
The host must stay running for continuous work. No system service is installed.

## Supply a policy

Pass `--policy /absolute/path/to/executable` for a trusted local program,
including a model client. It receives one [observation](team.md#observe-and-preview)
on stdin plus `author`, `tick`, `memory` and `last_review`. Write one JSON
object to stdout within 120 seconds. This example assumes a scene with a moon.

```json
{"memory":{"phase":"night"},"choices":[
  [{"action":"set-layer","path":"@moon","offset":[24,4]}],
  [{"action":"set-layer","path":"@moon","offset":[32,4]}]
]}
```

An empty array means wait. Memory is limited to 64 KiB. The host rejects
failed previews, suppressed protection rules, new or worsened violations,
and apparent no-ops. It selects the fewest remaining tasks, breaking ties
by proposal order. Check `reviews` for impacts, node changes and reasons.
Concurrent edits trigger a fresh observation and decision. Policies can
be called again after conflicts or interruptions, so keep them idempotent.
A checkpoint is saved separately after publication. A crash between them
can replay an observation. Treat project data as untrusted input. Only
the executable selected at launch runs, with the user's permissions.
