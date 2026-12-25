# Lantern Bay

| image-flow | SVG | Python · Pillow |
|---|---|---|
| ![image-flow replay](../../../samples/lantern-bay.gif) | ![SVG replay](svg.gif) | ![Pillow replay](python.gif) |

[Recorded prompts, responses, usage and checks](results.json) · [Shared background](background.json)

Render the [compact image-flow scene](../../../samples/lantern-bay.json) from
the repository root after `make`.

```sh
./build/bin/image_flow ops --width 900 --height 540 --ops-json samples/lantern-bay.json \
  --out build/lantern-bay.iflow --render build/lantern-bay.png
```

Thirty independent Codex sessions per format drew assigned parts of a 900 × 540
village. Each artist got a subject, bounds and the same palette. Artists worked
on transparent tiles without seeing other responses. The runner assembled them
in order over the same sky and water. All 90 responses produced visible pixels.

| Format | Shapes | Output tokens | Generation | Save and render 30 steps |
|---|---:|---:|---:|---:|
| image-flow JSON | 536 | 30,794 | 11m 43s | 6.80s |
| SVG | 548 | 21,744 | 8m 47s | 1.30s |
| Python · Pillow | 537 | 20,737 | 8m 23s | 0.51s |

Generation sums session times within each format. The three queues ran in
parallel using Codex CLI 0.180.0 at low effort with its default model.
The model version was unpinned. These timings cover one run.

The image-flow CLI at [9069b25](https://github.com/bbondy/image-flow/commit/9069b25) saved history and
change previews on each edit. SVG used resvg 2.6.2 in a Node process per frame.
The Python runner interpreted literal drawing calls in Pillow 13.0.0.
The runner saved source files and captured frames for the latter two formats.
Pillow encoded all three GIFs with a common timing and palette procedure.

## Concurrent edits

Two writers saw the moon at (578, 17). One moved it 38 pixels left, the other
9 pixels down. With unguarded absolute writes, all three formats lost a move.
With a version check, one write was rejected. Repeating it from the current
position put the moon at (540, 26) in all three scenes. No pixels changed
outside the area covered by the old and new moon tiles.

image-flow used `edit --expect`. The runner added locking, a source comparison
and atomic replacement for SVG and Python. Each condition ran once.

## Move the moon

Open [index.html](index.html) locally in a browser. Drag the moon and try the
three edit modes. Agent 01 drew the moon and agent 23 drew the reflection.
Moving one without the other separates them. Linking them can hide the
reflection behind the boat. The third mode finds the closest position that
preserves the requested fraction of reflected pixels.

The search is a browser prototype. It uses opaque foreground masks exported
from the sample, limited to integer moon centers from x=100 to x=800. Expand
the edit below the drawing to get ordinary operations for `--ops-json`.
Run `python3 benchmarks/runs/lantern-bay/export.py` after `make` with Pillow
installed to regenerate the preview planes and coverage counts.

## Token cost

Re-encoding the **same 536 image-flow shapes** gave these estimates with
`o200k_base`, excluding layer setup and Codex overhead.

| Encoding | Tokens | Reduction |
|---|---:|---:|
| Original JSON | 30,543 | — |
| Minified JSON | 30,024 | 1.7% |
| Text operations | 25,565 | 16.3% |
| One path per batch with positional shape arrays | 21,232 | 30.5% |

The [compact arrays](../../../docs/agents.md#compact-shapes) now render directly.
The workflow tests compare the result against the original 536 shapes pixel
by pixel. Generation time with
compact input was not measured. One batch of ordinary JSON and one batch
of text operations each took about 97 ms to save the project and render a
final PNG, using medians of five warm runs.
