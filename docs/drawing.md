# Drawing

Use `image_flow help ops draw-path` for parameters or `help ops --json` for
all operations. Coordinates start at the top left of the target layer. RGBA
channels range from 0 to 255. [Dusk](../samples/dusk.json) is a complete example.

## Paths and fills

```json
[
  {"action":"add-layer","id":"tile"},
  {"action":"draw-path","path":"@tile","d":"M8 8 H104 V76 H8 Z",
   "clip":"M0 0 H90 L48 96 H0 Z","stroke":[24,31,51],"stroke_width":3,
   "dash":[8,4],"stops":[[0,255,180,112],[0.5,236,92,64],[1,119,54,100]],
   "pattern":"dots","spacing":10,"ink":[255,255,255,120]},
  {"action":"drop-shadow","path":"@tile","offset":[4,6],"radius":5,"rgba":[0,0,0,110]}
]
```

`d` and `clip` use absolute or relative SVG M, L, H, V, Q, C and Z commands.
The clip applies to this operation. Supply a solid `fill` or increasing `stops`
of the form `[offset,r,g,b,a]` with offsets in [0,1]. Alpha defaults to 255.
`gradient-layer` accepts the same stops. Use `from_point` and `to_point` for a
linear gradient or `type=radial` with `center` and `radius`.

Patterns (`dots` or `stripes`) overlay the fill. Stroke comes last. Dash lengths
alternate between painted and empty segments. Antialiasing defaults to on.
`drop-shadow` bakes the shadow into the layer behind its pixels. Leave room for
the blur inside the layer.

## Brushes

```json
{"action":"draw-brush","path":"@ink","brush":"pencil","thickness":8,
 "points":[[8,20],[50,10],[90,38]],"pressure":[0.2,1,0.3],
 "texture":0.8,"rgba":[45,45,60,235]}
```

Choose `pencil`, `ink`, `watercolor`, `charcoal` or `stipple`. Pressure varies width
and opacity. Pass one value or one per point, from 0 to 1. Texture controls
the grain or stippling. Ink is smooth. A single point leaves a dab.
Use `target=mask` on a brush or path to paint a mask.

The older `{"strokes":[{"kind":"line","points":[[0,0],[20,16]]}]}` format also
works with `--ops-json`. It creates `@paper` and `@sketch` and translates `line`,
`light` and `shade` to pencil strokes. Use a blank canvas with the original dimensions.

## Components and canvas size

Use a layer or group as a template. Hide it with `set-group` or `set-layer`
and place visible copies with `instance`.

```text
instance path=@fir id=small offset=110,130 scale=0.6 rotate=-4 tint=26,45,85
trim-canvas padding=8
fit-canvas width=640 height=360 padding=12
```

Each instance has independent pixels, masks and IDs. Changes to the template
affect future copies only. Tint replaces RGB while multiplying existing alpha.

Trim and fit use the nontransparent bounds of the current composite. Hide any
opaque background first. Trim removes clear margins. Fit scales uniformly
and centers the artwork. Both update top-level transforms and keep the layer
stack. Neither measures artwork outside the current canvas.
