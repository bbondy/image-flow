# image-flow

Draw and edit layered images from the command line. Multiple agents can edit
the same `.iflow` project, reserve space and replay each author’s changes.

![Lantern Bay, a lakeside village drawn in 30 steps by Codex agents using image-flow](samples/lantern-bay.gif)

## Try it

[Install the build dependencies](docs/build.md), then render [a mountain lake at dusk](samples/dusk.json).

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
[Shared edits and history](docs/sessions.md) · [Inspection and MCP](docs/agents.md) · [SVG editing](docs/cli.md#svg-import) · [Benchmarks](docs/benchmarks.md)
