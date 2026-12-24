# JSON scripts and inspection

Run the [paper plane example](../samples/flight.json) to produce a GIF and a layered
project. Inspect the project and use a stable selector to move the plane.

```bash
bin=./build/bin/image_flow
"$bin" ops --width 320 --height 180 --ops-json samples/flight.json \
  --animate build/flight.gif --delay-cs 8 --out build/flight.iflow
"$bin" info --in build/flight.iflow --json
"$bin" ops --in build/flight.iflow --ops-json - --render build/landing.png <<'JSON'
[
  {"action":"set-group","path":"@plane","offset":[120,80]},
  {"action":"set-layer","path":"@wings","opacity":0.8,"visible":true}
]
JSON
```

`--ops-json` reads a file or standard input (`-`) as a nonempty array. Each object
has an `action` and the parameters listed by `image_flow help ops <action>`. Use
JSON numbers and booleans, arrays for colors and coordinate pairs, nested arrays
for points and color lists, and an array of names for blend lists. The original
text parameter values also work as strings. Use JSON as the only operation source
in a run. `--check` supports the same preflight as text scripts. Errors identify
the source and the zero-based operation index when available.

`info --json` writes one object with `width`, `height` and a `root` group. Groups
contain ordered `children`. Each node has a `type`, `name`, `id`, numeric `path`,
stable `selector`, `visible`, `opacity`, `blend`, `offset` and local transform
`matrix`. Layers also report `width`, `height` and `has_mask`. Pass `selector`
directly as a later operation's `path` or `parent`. The root has a null ID and
selector `/`.

## Discover operations

```sh
./build/bin/image_flow help ops --json
./build/bin/image_flow help ops draw-brush --json
```

The result maps actions to parameters. Each parameter reports its type, whether
it is required, and any fixed default, choices or bounds. Omitted parameters
can inherit values from the canvas or selected node. `anyOf` lists alternative
sets of required keys. Validate with `ops --check` and a project to catch
missing nodes, missing assets and other runtime constraints.

## Inspect pixels

```sh
./build/bin/image_flow inspect --in build/flight.iflow --path @plane \
  --region 220,10,100,100 --point 262,52 --thumbnail build/plane.png --size 160
```

The region is `x,y,width,height` in canvas coordinates. The result reports
`occupied` (nonzero alpha), `area`, and `bounds` in the same form or null for
an empty region. The sample point and thumbnail use the whole canvas.
`--path` isolates a layer or group, showing it and its ancestors with their
transforms, opacity and masks. Use repeatable `--hide @id` or `--show @id` for
preview overrides. None of these change the file.

## MCP

Start one stdio server per client. Give clients the same absolute project path
to [share edits](sessions.md). Adapt the paths in this client configuration.

```json
{
  "mcpServers": {
    "image-flow": {
      "command": "/absolute/path/image-flow/build/bin/image_flow",
      "args": ["mcp", "--project", "/absolute/path/village.iflow"]
    }
  }
}
```

| Tool | Input |
|---|---|
| `schema` | Optional `action` |
| `info` | No arguments. Returns the document, head and version |
| `inspect` | Optional `path`, `point`, `region`, `thumbnail` and `size` up to 1024 |
| `edit` | `ops` array, optional `author` and `expect` version |
| `history` | No arguments. Returns the revision tree and operations |
| `navigate` | `expect` and `action` of `undo`, `redo` or `checkout`. Checkout requires `revision` |

Call `info` to read the current version. For example, at version 2 an edit can
use the following arguments.

```json
{"author":"lee","expect":2,"ops":[{"action":"set-layer","path":"@roof","offset":[0,-2]}]}
```

The server implements the [MCP stdio transport](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports).
Calls are scoped to the configured project. File imports, font paths, image
exports, animation commands and project merges are CLI-only. Use trusted local
clients. A client can edit the entire project and read its history.
