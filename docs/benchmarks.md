# Drawing benchmarks

See [Lantern Bay](../benchmarks/runs/lantern-bay/) for the 90-session Codex comparison,
animated drawings, concurrent edits and token counts.

[The Firefly Express](../benchmarks/runs/commons/) compares 30 peers
who chose their own workflow with one artist. Replay the public messages
alongside both prints and hide each peer’s layers.

In the [directed run](../benchmarks/runs/specialists/), one director
assigned 59 specialists. Highlight individual edits or compare all three
prints at the original output budget. The [second pass](../benchmarks/runs/retouch/)
shows 60 edits and the alternatives the director discarded.

Run from the repository root after `make`.

## Moonpool

[Compare the drawings and read the results](../benchmarks/runs/moonpool/).
The self-contained [gallery](../benchmarks/runs/moonpool/index.html)
runs offline. Download it and open it locally, or rebuild it with the commands
below. Pick a favorite, reveal the methods, then use each slider to inspect
the work and messages one batch at a time.

### Replay recorded work

Run from the repository root. Choose an empty destination that does not exist yet.
The renderer and Python standard library are sufficient. Leave off `--projects`
if you only need the prints, verification and gallery.

```sh
make
python3 -m benchmarks.scale_review benchmarks/runs/moonpool/record.json build/prints --projects
build/bin/image_flow serve --project build/prints/compare.iflow --collaborate
```

`compare.iflow` opens just after the shared draft, with three alternatives waiting
for a human review. Open `sketches.iflow` instead to review the four independent
roughs on blank paper. Use **Compare pending drafts**, choose one, then publish.
[How to explore your own alternatives](workspace.md#explore-alternatives-in-parallel).

Each `edition-*.iflow` contains the accepted edits of one run or draft.
Keep the matching `.iflow.history` directory with the project. Replay checks
scores, budgets, branch choices and accepted layer changes. With `--projects`
it also verifies that every final project renders byte for byte like its direct
replay. Session identity checks run during capture when the private logs are
available. The public record omits session identifiers.

### Record another experiment

These commands use signed-in Codex CLI sessions and **consume model usage**.
The full experiment involves over a hundred artist sessions and dozens of
review sessions. The live run stores local session data under the chosen
directory. Use a new folder per run. To change the subject, add
`--brief my-brief.txt` to the first command. The harness appends the fixed
canvas and palette and passes the resulting brief to every stage.

```sh
trial=build/new-trial
python3 -m benchmarks.scale --live --projects "$trial"
python3 -m benchmarks.handoff --projects "$trial"
python3 -m benchmarks.scale_review "$trial" build/timed --judge --handoff
```

The optional continuations below reuse the original timed record. Run
`overtime` only when the solo artist ran out of time. It resumes the same
session with both token caps intact. The exploration run needs a valid opening
edit. The sketch trial starts from blank paper.

```sh
python3 -m benchmarks.overtime --projects "$trial"
python3 -m benchmarks.explore --projects "$trial"
python3 -m benchmarks.sketch --projects "$trial"
python3 -m benchmarks.scale_review "$trial" build/extended --judge --extend build/timed/record.json
```

If the solo continuation also exceeded its output budget on its last turn,
a separate panel can compare the complete over-budget response against the
unchanged team drawings. It leaves all earlier scores intact.

```sh
python3 -m benchmarks.full_solo "$trial" build/extended/record.json build/all-prints --judge
```

The wall clock limits which edits enter each print. An in-flight call can return
after the deadline or overspend the remaining tokens. Usage still counts.
A run missing an entire artist session fails validation. A fresh live run will
vary in speed, art and model choices.

## Compare image-flow, SVG and Python

The [recorded run](../benchmarks/runs/muse-glimmer/) used the local
`muse-glimmer-1.5:latest` model. Recompute it offline or record another model
installed in Ollama. Use a new folder for each run.

```sh
python3 -m venv build/bench-env
build/bench-env/bin/pip install Pillow
py=build/bench-env/bin/python
"$py" benchmarks/compare.py benchmarks/runs/muse-glimmer
"$py" benchmarks/test_compare.py
"$py" benchmarks/compare.py build/another-run --model muse-glimmer-1.5:latest
```

| Format | Badge | Walls | Roof | Mean |
|---|---:|---:|---:|---:|
| image-flow JSON | 0.9703 | 1.0000 | 0.9744 | 0.9816 |
| SVG | 0.9979 | 1.0000 | 0.9968 | 0.9982 |
| Python with Pillow | 0.9653 | 1.0000 | 0.9170 | 0.9608 |

These are nine single responses on three 96×96 geometry tasks. Each interface
gets the same drawing brief and its own syntax instructions. The roof is scored
alone using fixed wall bounds. Targets use 16 geometry samples per pixel.
All nine answers parsed. Edge coverage affects the score even when coordinates
are correct. This run says little about complex drawings or collaboration.

The [scorer](../benchmarks/compare.py) accepts filled rectangles, circles and
polygons. For Python it interprets literal Pillow calls without executing the
response. Each record includes the model digest, prompt, settings, raw answer,
token count and elapsed request time, which can include model loading.

## Test a JSON agent on a shared drawing

```sh
python3 benchmarks/run.py --label reference
python3 benchmarks/run.py --label saved --answers benchmarks/reference
python3 benchmarks/run.py --label candidate --agent ./my-model-wrapper
```

The reference run checks the scorer against known answers. To compare agents,
run the same wrapper with each model or save their responses as `badge.json`,
`walls.json` and `roof.json` in separate answer directories.

A wrapper reads one JSON object on stdin and writes one array of operations to
stdout. The object contains the prompt, task name, instructions, permitted
operations and current document tree. Each invocation gets 120 seconds by
default. Put `--timeout` before `--agent` to change it.

The first task draws a badge. The second draws walls and a door. A fresh
invocation then adds a roof using the previous operations and measured bounds.
Each role must create one named layer and draw only on that layer. The final
score includes the previous role's work.

`inspect --against target.iflow` compares same-size composites. At each pixel
it takes the largest absolute difference in premultiplied RGBA, normalized to
0–1. Similarity is one minus the average across pixels occupied in either
image. Two empty images score 1. Invalid responses score 0. The report includes
changed pixels, operation count, elapsed time and the mean of the three scores.
This measures agreement with specific geometry and colors. It does not rate
artistic quality.

## Gyre

[The finished print](../samples/gyre.png) · [Source](../benchmarks/gyre.py) · [Workspace controls](workspace.md)

```sh
python3 -m benchmarks.gyre --projects build/gyre-run
build/bin/image_flow serve --project build/gyre-run/gyre.iflow --collaborate
```

Use a new output directory. A hundred deterministic local artists each paint one
koi and change a neighbor's markings. The runner publishes ten contributions per
batch. It checks that moving the light reopens an alignment task, requests a
revision, verifies that a newcomer can retrieve the earlier review, and stages
two competing edits to one marking. The second artist revises a different fish
after the rejected publication. One proposal remains available for human review.

The run verifies 100 distinct shapes with a different creator and final editor,
700 retained shapes on the shared fish layer, and one resolved conflict. In a
reference run, the full observation serialized to 175,248 bytes. A 36 × 20 crop
requested with the same layer selector used 4,788 bytes without image data.
`metrics.json` records the measurements. These are JSON sizes. No model tokens
are consumed. The run exercises scripted policies and serialized publications,
with no claim about independent model quality or 100 simultaneous writers.

Open `compare.html` alongside its PNGs for a randomized blind choice between
the first pass and the revised print. The page reveals the selection locally
and sends no votes anywhere.
