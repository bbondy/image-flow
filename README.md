# image-flow

Draw and edit layered images from the command line. Save the layers in an
`.iflow` project, render a PNG, or record the edits as an animated GIF.

![Dusk over a mountain lake, drawn by samples/dusk.json](tests/fixtures/dusk.png)

## Try it

[Install the build dependencies](docs/build.md), then render [the scene above](samples/dusk.json).

```sh
make
bin=./build/bin/image_flow
"$bin" ops --width 480 --height 300 --ops-json samples/dusk.json \
  --out build/dusk.iflow --render build/dusk.png
"$bin" serve --project build/dusk.iflow
```

Open the printed URL. In another terminal, move the moon and watch the preview update.

```sh
./build/bin/image_flow edit --project build/dusk.iflow --op 'set-layer path=@moon offset=-60,12'
```

[CLI reference](docs/cli.md) · [Drawing](docs/drawing.md) · [Animation and viewer](docs/animation.md) ·
[Shared edits and history](docs/sessions.md) · [JSON and MCP](docs/agents.md) · [Benchmarks](docs/benchmarks.md)
