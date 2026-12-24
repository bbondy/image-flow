# Drawing benchmarks

Run from the repository root after `make`. No model or service is bundled.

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
