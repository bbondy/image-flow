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

`--ops-json` reads a file or standard input (`-`). Pass a nonempty array of
operations or a [compact shapes block](#compact-shapes). Each ordinary operation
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

## Compact shapes

Set the layer path once and list the shapes in drawing order. A block can
stand alone for an existing layer or appear alongside ordinary operations.

```sh
./build/bin/image_flow ops --width 96 --height 96 --render build/house.png --ops-json - <<'JSON'
[
  {"action":"add-layer","id":"house"},
  {"path":"@house","shapes":[
    ["rect",[220,182,130],16,40,64,48],
    ["rect",[44,50,70],40,60,16,28],
    ["poly",[188,60,45],[[8,40],[48,8],[88,40]]],
    ["circle",[255,239,181,200],52,75,2]
  ]}
]
JSON
```

Most entries start with a tag and an RGB or RGBA byte array. Alpha defaults to
255. Coordinates are integers in layer space. Rectangles, ellipses, circles
and polygons are filled.

| Tag | Arguments after color |
|---|---|
| `rect` | x, y, width, height |
| `round-rect` | x, y, width, height, corner radius |
| `ellipse` | center x, center y, radius x, radius y |
| `circle` | center x, center y, radius |
| `poly` | One array of at least three `[x,y]` pairs |
| `line` | x0, y0, x1, y1 |
| `polyline` | One array of at least two `[x,y]` pairs |

`help ops --json` lists the entry order under `compact` on each supported
action. For curves and pressure strokes use the following compact entries.

```json
{"path":"@ink","shapes":[
  ["path","M2 4 Q50 88 96 4 L90 60 H8 Z",
    {"stops":[[0,255,210,105],[1,192,32,60]],"clip":"M0 0H90V80H0Z",
     "pattern":"dots","ink":[48,20,25,100],"spacing":6}],
  ["brush",[28,31,48],[[3,5],[40,32],[95,5]],
    {"brush":"ink","thickness":6,"pressure":[0.2,1,0.1],"texture":0.4}]
]}
```

The final object accepts [path or brush options](drawing.md) including gradients,
Béziers, clipping, stippling and variable stroke widths. Use `{}` for brush
defaults. A path needs paint. Options cannot replace positional fields, change
the layer or switch to a mask. Use the ordinary action for masks. Every shape counts as one operation for `--frame-every`. A single
`edit` call still produces one atomic revision. Validation errors include the
zero-based shape index, for example `stdin[1].shapes[2]`.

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

Add `--spatial` to list overlapping layer pairs and their shared pixel counts.
With `--point`, `hits` lists layers from front to back with their creator and
alpha. `largest_empty` is the largest clear rectangle inside the region or
null if none fits. It excludes active [reservations](sessions.md#reserve-space).
Hide opaque backgrounds with `--hide` to find space above them.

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
| `svg` | Render the layered scene as SVG text. Set `strict` to reject raster fallback. |
| `inspect` | Optional `path`, `point`, `region`, `spatial`, `thumbnail` and `size` up to 1024 |
| `edit` | `ops` array or compact shapes block, optional `author` and `expect` version |
| `reserve` | No arguments to list. Use `author` with `region` and optional `ttl` in seconds to claim, or `release` with the claim ID |
| [`team`](team.md) | `status`, `plan`, `trace`, `presence`, `observe`, `preview`, `signal`, `studio`, `merge`, `remember`, `recall`, `counterfactual` or [`workspace`](workspace.md). Supply `expect` for versioned writes |
| `history` | No arguments. Returns the revision tree and operations |
| `navigate` | `expect` and `action` of `undo`, `redo`, `checkout` (with `revision`) or `undo-author` (with `target`). Optional `author` identifies the caller |

Call `info` to read the current version. For example, at version 2 an edit can
use the following arguments.

```json
{"author":"lee","expect":2,"ops":[{"action":"set-layer","path":"@roof","offset":[0,-2]}]}
```

Edits and selective undo return three PNG content blocks. `feedback.before`,
`feedback.after` and `feedback.diff` index those blocks. The JSON also includes
`feedback.changed_pixels` and `feedback.bounds` in canvas coordinates.

The server implements the [MCP stdio transport](https://modelcontextprotocol.io/specification/2025-11-25/basic/transports).
Calls are scoped to the configured project. File imports, font paths, image
exports, animation commands and project merges are CLI-only. Use trusted local
clients. A client can edit the entire project and read its history.
