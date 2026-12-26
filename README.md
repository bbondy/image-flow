# image-flow

Draw and edit layered images from the command line. Agents can share an
`.iflow` project, [publish their plans](docs/studio.md) and compare a scene
with and without a proposed layer before committing it.

<p align="center">
  <img src="tests/fixtures/dusk.png" width="48%" alt="Dusk over a mountain lake">
  <img src="samples/lantern-bay.gif" width="50%" alt="Lantern Bay, a lakeside village drawn in 30 steps by Codex agents">
</p>

[Dusk source](samples/dusk.json) · [Lantern Bay source](samples/lantern-bay.json) · [How 30 agents drew it](benchmarks/runs/lantern-bay/) · [High water, a flood and rescue experiment](benchmarks/runs/flood/)

[![Cocodona 250 at sunrise, with a winding sandstone trail through red rock country](samples/cocodona.png)](samples/cocodona.svg)

[Cocodona source](samples/cocodona.json) · [Scalable SVG](samples/cocodona.svg) · [Two edits that conflict only together](benchmarks/runs/switchbacks/)

[100 artists, seven simulated days](benchmarks/runs/harbor/) · [Two-minute replay](benchmarks/runs/harbor/week.gif) · [Compare six ways to coordinate](benchmarks/runs/harbor/#a-separate-30-plot-trial) · [What changed when artists shared plans](benchmarks/runs/studio/)

<p align="center">
  <img src="benchmarks/runs/direction/crew.png" width="49%" alt="Sky ferry by 30 artists and one director">
  <img src="benchmarks/runs/direction/solo.png" width="49%" alt="Sky ferry by a single artist">
</p>

[The last sky ferry · 30 artists and one director vs. one artist](benchmarks/runs/direction/) · [How artists share outlines](docs/studio.md#share-the-geometry-where-layers-meet) · [What seven specialists changed in two rounds of review](benchmarks/runs/atelier/)

<p align="center">
  <a href="benchmarks/runs/atelier/solo.png"><img src="benchmarks/runs/atelier/solo.png" width="49%" alt="The moonlit sky ferry by one artist"></a>
  <a href="benchmarks/runs/evolution/evolved.png"><img src="benchmarks/runs/evolution/evolved.png" width="49%" alt="The sky ferry with a brighter lantern and the sailboat reflected in the water"></a>
</p>

[Moonlit ferry · 30 proposed edits, two kept](benchmarks/runs/evolution/) · [With starlit spray](benchmarks/runs/evolution/spray.png)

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
[Shared edits and history](docs/sessions.md) · [Agent collaboration](docs/team.md) · [Independent workers](docs/workers.md) · [Compact JSON](docs/agents.md#compact-shapes) · [Inspection and MCP](docs/agents.md) · [SVG rendering](docs/cli.md#svg-rendering) · [SVG editing](docs/cli.md#svg-import) · [Benchmarks](docs/benchmarks.md)
