# image-flow

`image-flow` is a scriptable, layered image editor. Replay text or JSON edits, save the layer stack, and render the result from the command line.

## Features
- [JSON scripts and project inspection](#json-scripts-and-inspection)
- [Stable layer and group IDs](#stable-layer-and-group-ids)
- [Animated GIFs](#animated-gifs) with timed frames or automatic capture
- BMP, PNG, GIF and JPEG input and output (JPEG via libjpeg-turbo)
- WebP encode and decode via `cwebp` and `dwebp` tooling (optional)
- Layer and group compositing with transforms, masks, and blend modes
- IFLOW project format for full layer-stack serialization
- CLI ops pipeline for reproducible edits from shell scripts
- Procedural drawing, filtering, color grading, texturing, and geometry ops

## Build
Install dependencies with `brew install cairo harfbuzz freetype jpeg-turbo nlohmann-json` or `apt install pkg-config zlib1g-dev libcairo2-dev libharfbuzz-dev libfreetype-dev libturbojpeg0-dev nlohmann-json3-dev`.

Requires a C++17 compiler and development headers for Cairo, HarfBuzz, FreeType, libjpeg-turbo, nlohmann/json and zlib 1.2.9+. PNG supports non-interlaced 8-bit RGB and RGBA, including compressed input. PNG imports multiply per-pixel alpha by the optional layer import alpha.

```bash
make
```

Binaries:
- `build/bin/image_flow`
- `build/bin/generate_samples`
- `build/bin/tests`

## JSON scripts and inspection

Run the [paper plane example](samples/flight.json) to produce a GIF and a layered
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

## CLI Commands
```bash
./build/bin/image_flow help
./build/bin/image_flow help ops
```

- `image_flow new --width <w> --height <h> --out <project.iflow>`
- `image_flow new --from-image <file> [--fit <w>x<h>] --out <project.iflow>`
- `image_flow info --in <project.iflow> [--json]`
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

All draw ops support:
- required: `path=<layer_path>`
- optional: `target=image|mask` (default `image`)
- required for drawing color: `rgba=r,g,b,a`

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
  --op "draw-bezier path=/0 x0=20 y0=200 cx1=90 cy=80 cx2=210 cy=80 x1=280 y1=200 rgba=0,255,255,255"
```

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

## Example Ops Workflow
```bash
./build/bin/image_flow new --from-image samples/tahoe200-finish.webp --fit 1400x900 --out build/output/images/demo.iflow

./build/bin/image_flow ops \
  --in build/output/images/demo.iflow \
  --out build/output/images/demo.iflow \
  --op "add-layer name=Sketch width=1400 height=900 fill=0,0,0,0" \
  --op "import-image path=/1 file=samples/tahoe200-finish.webp" \
  --op "apply-effect path=/1 effect=grayscale" \
  --op "apply-effect path=/1 effect=invert" \
  --op "gaussian-blur path=/1 radius=8 sigma=3.6" \
  --op "set-layer path=/1 blend=color-dodge opacity=0.95" \
  --render build/output/images/demo.png
```

## Sample Scripts
Run one script:
```bash
./sample_scripts/iflow_pencil_sketch_example.sh
```

Run all scripts:
```bash
./sample_scripts/run_all.sh
# or
make run-scripts
```

Current sample scripts:
- `sample_scripts/iflow_ops_example.sh`
- `sample_scripts/iflow_orbital_wireframe_example.sh`
- `sample_scripts/iflow_mask_etch_example.sh`
- `sample_scripts/iflow_chroma_tunnel_example.sh`
- `sample_scripts/iflow_pencil_sketch_example.sh`

## Sample Generator
```bash
./build/bin/generate_samples
```

## Tests
```bash
make test
```

## Output Artifacts
- App output images: `build/output/images`
- Test output artifacts: `build/output/test-images`

## Checking scripts
Use `image_flow ops --check --ops-file edits.ops` for syntax and value checks. Supply an input project or dimensions to also run the operations in memory and check paths and assets. Neither form writes outputs. `image_flow help ops <action>` lists the accepted parameters. Normal runs validate syntax before the first op. Runtime errors such as missing assets can still occur during execution.

## Direct edits
`image_flow ops --from-image samples/smiley.png --op "apply-effect path=/0 effect=grayscale" --render gray.png`

Use `--out` to also keep the layered project. Scripts using `emit` may omit both final output flags.

## SVG import
 Use `new --from-image`, `ops --from-image` or `import-image` with SVG. The supported subset includes groups, rectangle, circle, ellipse, line, polygon, polyline, and M/L/H/V/Q/C/Z paths (absolute and relative), with presentation attributes for fill, stroke, stroke width and opacity. CSS, external assets and gradients are outside this subset.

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
order and save as version 3, which requires an updated reader. Combine agents'
edits into one stream or serialize writes to the same project file.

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

## Animated GIFs
Turn an existing script into a time lapse without editing the script.

```bash
./build/bin/image_flow ops --width 600 --height 450 --ops-file drawing.ops \
  --animate drawing.gif --frame-every 5 --delay-cs 8 --render final.png
```

This captures every fifth edit and the final state if the last interval is incomplete.
Use `--frame-every 1` for every edit. `emit` does not count. For manual timing, omit
`--frame-every` and use explicit frames. `--delay-cs` sets the default duration in
either mode, and an explicit frame can override it.

Run `./sample_scripts/iflow_animation_example.sh` to animate a layer's position and opacity.
Use `ops --animate out.gif --loop-count 0` with one or more `frame delay_cs=10` commands.
The delay is in hundredths of a second (1–65535, default 10). A loop count of zero repeats
forever. Each frame captures the current composite. Use an opaque background layer for
predictable GIF colors. The encoder uses a shared palette of up to 256 colors, quantizing
larger palettes. It stores RGB snapshots in a temporary file, so allow about three bytes
per pixel per frame on disk. You can still use `emit`, `--render` and `--out` in the same run.
