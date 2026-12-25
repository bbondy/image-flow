# CLI reference

Examples run from the repository root. See [JSON, inspection and schema](agents.md), [drawing](drawing.md), [shared projects](sessions.md) and [animation](animation.md).

```bash
./build/bin/image_flow help
./build/bin/image_flow help ops
```

- `image_flow new --width <w> --height <h> --out <project.iflow>`
- `image_flow new --from-image <file> [--fit <w>x<h>] --out <project.iflow>`
- `image_flow info --in <project.iflow> [--json]`
- `image_flow inspect --in <project.iflow> [--spatial] [--point x,y] [--region x,y,width,height]`
- [Shared edits, reservations and history](sessions.md)
- `image_flow render --in <project.iflow> --out <image.{png|bmp|jpg|gif|webp|svg}>`
- `image_flow ops --in <project.iflow> --out <project.iflow> --op "<action key=value ...>" [--op ...]`
- `image_flow ops --in <project.iflow> --out <project.iflow> --ops-file <ops.txt>`
- `cat ops.txt | image_flow ops --in <project.iflow> --out <project.iflow> --stdin`

CLI behavior notes:
- `new`: choose exactly one source mode:
  - `--width/--height` for a blank project, or
  - `--from-image` (optionally with `--fit`) to seed from an image.
- `ops`: choose exactly one input mode:
  - `--in <project.iflow>`,
  - `--from-image` to edit an image directly, or
  - `--width/--height` to start from an empty in-memory document.
- `--op` tokenization supports quoted values:
  - `name="Layer One"` or `name='Layer One'`
  - Escape quote or backslash inside values with `\`.

## Blend Modes
- `normal`
- `multiply`
- `screen`
- `overlay`
- `darken`
- `lighten`
- `add`
- `subtract`
- `difference`
- `color-dodge`

## IFLOW Ops
### Structure
- `instance`, `merge-project`, `trim-canvas`, `fit-canvas`
- `add-layer`
- `add-group`
- `add-grid-layers`
- `set-layer`
- `set-group`
- `import-image`
- `resize-layer`

### Transform
- `set-transform`
- `concat-transform`
- `clear-transform`

`set-transform` and `concat-transform` support:
- `matrix=a,b,c,d,tx,ty`
- or composed params: `translate=x,y` `scale=s|sx,sy` `skew=degx,degy` `rotate=deg` `pivot=x,y`

### Drawing
- `draw-path`, `draw-brush`, `draw-text`, `drop-shadow`
- `draw-fill`
- `draw-line`
- `draw-rect`
- `draw-fill-rect`
- `draw-round-rect`
- `draw-fill-round-rect`
- `draw-ellipse`
- `draw-fill-ellipse`
- `draw-polyline`
- `draw-polygon`
- `draw-fill-polygon`
- `draw-flood-fill`
- `draw-circle`
- `draw-fill-circle`
- `draw-arc`
- `draw-quadratic-bezier`
- `draw-bezier`

Drawing operations use layer-local pixel coordinates. For masks use `target=mask`.
For the full parameter list, run `./build/bin/image_flow help ops <action>`.

Draw op parameter reference:
- `draw-fill`: `path rgba [target]`
- `draw-line`: `path x0 y0 x1 y1 rgba [target]`
- `draw-rect`: `path x y width height rgba [target]`
- `draw-fill-rect`: `path x y width height rgba [target]`
- `draw-round-rect`: `path x y width height radius rgba [target]`
- `draw-fill-round-rect`: `path x y width height radius rgba [target]`
- `draw-ellipse`: `path cx cy rx ry rgba [target]`
- `draw-fill-ellipse`: `path cx cy rx ry rgba [target]`
- `draw-polyline`: `path points=x0,y0;x1,y1;... rgba [target]`
- `draw-polygon`: `path points=x0,y0;x1,y1;... rgba [target]`
- `draw-fill-polygon`: `path points=x0,y0;x1,y1;... rgba [target]`
- `draw-flood-fill`: `path x y rgba [tolerance] [target]`
- `draw-circle`: `path cx cy radius rgba [target]`
- `draw-fill-circle`: `path cx cy radius rgba [target]`
- `draw-arc`: `path cx cy radius rgba (start_rad/end_rad | start_deg/end_deg) [counterclockwise] [target]`
- `draw-quadratic-bezier`: `path x0 y0 cx cy x1 y1 rgba [target]`
- `draw-bezier`: `path x0 y0 cx1 cy1 cx2 cy2 x1 y1 rgba [target]`

Drawing examples:
```bash
./build/bin/image_flow ops --in in.iflow --out out.iflow \
  --op "draw-round-rect path=/0 x=40 y=30 width=220 height=140 radius=18 rgba=255,200,40,255" \
  --op "draw-fill-round-rect path=/0 x=48 y=38 width=204 height=124 radius=14 rgba=20,20,30,220"

./build/bin/image_flow ops --in in.iflow --out out.iflow \
  --op "draw-polyline path=/0 points=20,20;120,40;200,25;260,90 rgba=0,255,255,255" \
  --op "draw-flood-fill path=/0 x=80 y=80 rgba=30,80,200,255 tolerance=12"

./build/bin/image_flow ops --in in.iflow --out out.iflow \
  --op "draw-arc path=/0 cx=160 cy=120 radius=70 start_deg=350 end_deg=20 counterclockwise=false rgba=255,0,0,255" \
  --op "draw-quadratic-bezier path=/0 x0=20 y0=180 cx=140 cy=40 x1=280 y1=180 rgba=255,255,0,255" \
  --op "draw-bezier path=/0 x0=20 y0=200 cx1=90 cy1=80 cx2=210 cy2=80 x1=280 y1=200 rgba=0,255,255,255"
```

### Masks and Pixels
- `mask-enable`
- `mask-clear`
- `mask-set-pixel`
- `fill-layer`
- `set-pixel`

### Procedural and Noise
- `gradient-layer` (`linear` or `radial`)
- `checker-layer`
- `noise-layer`
- `fractal-noise`
- `hatch`
- `pencil-strokes`

### Color and Tone
- `apply-effect effect=grayscale|sepia|invert|threshold`
- `replace-color`
- `channel-mix` (3x3 RGB matrix)
- `levels`
- `gamma`
- `curves`

### Filtering and Morphology
- `gaussian-blur`
- `edge-detect method=sobel|canny`
- `morphology op=erode|dilate`

## Checking scripts
Use `image_flow ops --check --ops-file edits.ops` for syntax and value checks. Supply an input project or dimensions to also run the operations in memory and check paths and assets. Neither form writes outputs. `image_flow help ops <action>` lists the accepted parameters. Normal runs validate syntax before the first op. Runtime errors such as missing assets can still occur during execution.

## Direct edits
`image_flow ops --from-image samples/smiley.png --op "apply-effect path=/0 effect=grayscale" --render gray.png`

Use `--out` to also keep the layered project. Scripts using `emit` may omit both final output flags.

## SVG import
Use `new --from-image`, `ops --from-image` or `import-image` with SVG. The supported subset includes groups, rectangle, circle, ellipse, line, polygon, polyline, and M/L/H/V/Q/C/Z paths (absolute and relative), with presentation attributes for fill, stroke, stroke width and opacity. CSS, external assets and gradients are outside this subset.

SVG imports retain their XML in the project. `info --json` lists named elements
under `svg_elements`. The layer selector and the SVG element ID are separate.

```sh
bin=./build/bin/image_flow
echo '<svg width="64" height="64"><circle id="sun" cx="32" cy="32" r="20"/></svg>' > build/sun.svg
"$bin" new --from-image build/sun.svg --out build/sun.iflow
"$bin" edit --project build/sun.iflow --author ada \
  --op 'set-svg path=@1 element=sun attribute=fill value=#faad38'
"$bin" render --in build/sun.iflow --svg-source @1 --out build/edited.svg
```

`set-svg` changes one geometry, transform or presentation attribute. Missing
or duplicate IDs fail the batch. `--svg-source` exports that layer’s XML,
excluding project transforms, opacity and masks. Ordinary rendering composites
the project. Pixel edits, resizing and `--fit` rasterize the affected layer.
Retained sources are limited to 1 MiB each.

## Stable layer and group IDs
Use `info` to see both the current path and the stable ID for each node. All `path` and
`parent` arguments accept either form. The root is always `/`.

```bash
./build/bin/image_flow ops --width 320 --height 180 --out scene.iflow \
  --op "add-group id=scene" --op "add-layer parent=@scene id=ink" \
  --op "duplicate-node path=@scene id=backup index=0" \
  --op "draw-line path=@ink x0=10 y0=10 x1=300 y1=120 rgba=5,10,30,255"
./build/bin/image_flow info --in scene.iflow
```

IDs are case-sensitive and unique within a project. Choose up to 128 ASCII letters,
digits, underscores, dots and hyphens, starting with a letter or underscore. Omit
`id` for an automatic number. Moves and renames preserve IDs. Duplicating a group
gives all its descendants new IDs. Older IFLOW files receive numeric IDs in tree
order and save as version 5, which requires an updated reader. Use [edit](sessions.md) for shared projects.

## Editing the layer stack
`info` prints numeric paths. Use `duplicate-node path=/0 parent=/1 index=0`, `move-node path=/1/0 index=0` or `delete-node path=/2`. The destination defaults to the root and its last position. Indices are zero-based and refer to the final order after removal. Paths are resolved at each step. Duplicates have independent pixels, masks and children.

## Styled strokes
Lines, polylines, polygon outlines and both Bézier operations accept `stroke_width`, `cap`, `join`, `miter_limit` and `antialias`. Styled strokes composite over existing pixels. Omitting all style keys keeps the original pixel replacement behavior.

```text
draw-quadratic-bezier path=/0 x0=10 y0=50 cx=80 cy=0 x1=150 y1=50 rgba=40,90,150,255 stroke_width=9 cap=round antialias=true
draw-line path=/0 x0=10 y0=70 x1=150 y1=70 rgba=40,90,150,255 stroke_width=9 cap=butt
```

## Fit and crop
With `new` or `ops --from-image`, add `--fit 320x180 --fit-mode contain --background 255,255,255,255` to pad the image, or `--fit-mode cover --anchor top` to fill and crop. Defaults are stretch, transparent padding and center. Anchors are center, left, right, top and bottom. Centering leaves the extra pixel on the right or bottom when padding or cropping odd differences. `resize-layer` accepts `fit_mode`, `background` and `anchor` with the same meanings.

## Text
`draw-text path=/0 text="Café au lait" font="/path/to/font.ttf" size=36 x=160 y=64 align=center rgba=24,36,70,200`

Use an explicit outline font and single-line UTF-8 text. FreeType renders at the requested pixel size (1–4096) and HarfBuzz shapes a single run. The point is the baseline, with left, center or right alignment by advance width. Missing glyphs are errors. Text clips to the target and supports `target=mask`. There is no font fallback, line wrapping or mixed-direction layout.

## Drawable API
`Drawable` supports both immediate primitives and retained path drawing.

Path model:
- `beginPath()`
- `moveTo(x, y)`
- `lineTo(x, y)`
- `quadraticCurveTo(cx, cy, x, y)`
- `bezierCurveTo(cx1, cy1, cx2, cy2, x, y)`
- `closePath()`
- `stroke(color)`
- `fillPath(color)`

Stroke style controls:
- `setLineWidth(width)`
- `setLineCap(Butt|Round|Square)`
- `setLineJoin(Miter|Round|Bevel)`
- `setMiterLimit(limit)`

Shape and fill primitives:
- `fill`, `line`
- `rect`, `fillRect`
- `roundRect`, `fillRoundRect`
- `ellipse`, `fillEllipse`
- `circle`, `fillCircle`
- `polyline`, `polygon`, `fillPolygon`
- `arc(..., counterclockwise)`
- `floodFill(x, y, color, tolerance)`

## SVG rendering

Choose an `.svg` extension with `render --out`, `ops --render` or `emit`.
Use `--svg-strict` for an error if any raster content is required.

```sh
bin=./build/bin/image_flow
"$bin" ops --width 900 --height 540 --ops-json samples/lantern-bay.json \
  --out build/bay.iflow --render build/bay.svg --svg-strict
"$bin" render --in build/bay.iflow --out build/second.svg --svg-strict
```

Render the [Cocodona poster](../samples/cocodona.svg) entirely as vectors.

```sh
./build/bin/image_flow ops --width 1440 --height 900 --ops-json samples/cocodona.json \
  --svg-strict --render build/cocodona.svg
```

Layers and groups keep stable IDs (`layer-moon` for `@moon`), names,
creators, ordering, visibility, transforms and opacity. Simple geometry,
Bézier curves, paths, clips, gradients and supported imported geometry stay
vector. Imported element IDs get a layer prefix. The export contains the
current pose. Rules and edit history stay in image-flow.

IFLOW v7 stores drawing commands alongside pixels. Existing projects still
load. Re-run the original script to recover geometry for older raster layers.
Use `info --json` to check each layer's `content` (drawing, svg or raster).
Masks, brushes, text, patterns, unsupported effects, arbitrary pixel writes
and command lists over 1 MiB can require an embedded PNG for that layer.
Add and subtract blending require a full composite. Other blend modes use
CSS. Browser antialiasing, stroke alignment and translucent overdraw can
differ from native pixels. Use PNG for an exact native rendering. The SVG
importer accepts a smaller subset than browsers.
