# image-flow

Draw and edit layered images from the command line. Agents can share an
`.iflow` project, [publish their plans](docs/studio.md) and compare a scene
with and without a proposed layer before committing it.

[Open the collaboration workspace](docs/workspace.md) to edit individual shapes,
review visual proposals, subscribe to changes and delegate tasks.

[Print Lab · Compare three workflows across five subjects](benchmarks/runs/print-lab/) · [Refine a print with specialist critics](docs/refinement.md)

[First Snow](benchmarks/runs/first-snow/) · [Coordinate five artists and five voters](docs/workspace.md#coordinate-five-artists-and-five-voters)

[Explore alternatives in parallel](docs/workspace.md#explore-alternatives-in-parallel) · [Compare one artist with teams of 5, 20 and 100](benchmarks/runs/moonpool/)

[![Gyre, a school of 100 koi](samples/gyre.png)](docs/workspace.md)

[Reproduce Gyre](docs/benchmarks.md#gyre) · [Renderer and artist policies](benchmarks/gyre.py)

<p align="center">
  <img src="tests/fixtures/dusk.png" width="48%" alt="Dusk over a mountain lake">
  <img src="samples/lantern-bay.gif" width="50%" alt="Lantern Bay, a lakeside village drawn in 30 steps by Codex agents">
</p>

[Dusk source](samples/dusk.json) · [Lantern Bay source](samples/lantern-bay.json) · [How 30 agents drew it](benchmarks/runs/lantern-bay/) · [High water, a flood and rescue experiment](benchmarks/runs/flood/)

[![Cocodona 250 at sunrise, with a winding sandstone trail through red rock country](samples/cocodona.png)](samples/cocodona.svg)

[Cocodona source](samples/cocodona.json) · [Scalable SVG](samples/cocodona.svg) · [Two edits that conflict only together](benchmarks/runs/switchbacks/)

![The Firefly Express crossing a stone viaduct at dusk](benchmarks/runs/retouch/retouched.png)

30+ agents coordinated on *The Firefly Express*.

[100 artists, seven simulated days](benchmarks/runs/harbor/) · [Two-minute replay](benchmarks/runs/harbor/week.gif) · [Compare six ways to coordinate](benchmarks/runs/harbor/#a-separate-30-plot-trial) · [What changed when artists shared plans](benchmarks/runs/studio/)

## Try it

[Install the build dependencies](docs/build.md), then render Dusk.

```sh
make
bin=./build/bin/image_flow
"$bin" ops --width 480 --height 300 --ops-json samples/dusk.json \
  --out build/dusk.iflow --render build/dusk.png
"$bin" serve --project build/dusk.iflow
```

Open the printed URL. In another terminal, move the moon and watch the preview update.

```sh
./build/bin/image_flow edit --project build/dusk.iflow --author ada --op 'set-layer path=@moon offset=-60,12'
```

[CLI reference](docs/cli.md) · [Drawing](docs/drawing.md) · [Animation and viewer](docs/animation.md) ·
[Shared edits and history](docs/sessions.md) · [Agent collaboration](docs/team.md) · [How artists share outlines](docs/studio.md#share-the-geometry-where-layers-meet) · [Independent workers](docs/workers.md) · [Compact JSON](docs/agents.md#compact-shapes) · [Inspection and MCP](docs/agents.md) · [SVG rendering](docs/cli.md#svg-rendering) · [SVG editing](docs/cli.md#svg-import) · [Benchmarks](docs/benchmarks.md)
