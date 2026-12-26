# Animation and viewer

```sh
bin=./build/bin/image_flow
"$bin" ops --width 320 --height 180 --ops-json samples/flight.json \
  --animate build/flight.gif --out build/flight.iflow --delay-cs 8
"$bin" serve --project build/flight.iflow --animation build/flight.gif --port 8080
```

Open the URL in Brave or Chrome. Choose **Project** to toggle layers, zoom
or read RGBA values under the pointer. **History** appears after the first
[shared edit](sessions.md). **Animation** plays and scrubs the supplied GIF
in browsers with WebCodecs `ImageDecoder`. GIF frames are flattened.
**Save PNG** downloads the displayed preview, capped at 8192 pixels per side
for projects. Visibility changes stay in the browser.

**Activity** lists revisions on the current branch. Select one to see its
before, change and after thumbnails. Use the author menu and press Play to
step through that agent’s edits, beginning with the state just before their
first edit. Each frame shows the whole project at that revision. The colored
dots in Layers identify original creators. Reset view follows live changes.

Use [Studio](workspace.md) for live cursors, reviews, tasks and discussions. Add
`--collaborate` to enable local review and task controls.

The viewer binds to `127.0.0.1` and checks for changes every 750 ms.
Use `--port 0` to pick a free port. Stop it with Ctrl+C.

## Capture modes

For an existing drawing script, add `--animate build/progress.gif --frame-every 5`.
This captures every fifth edit and any remaining edits at the end. `emit` does
not count. For manual timing use `frame` and `keyframe` instead.

```sh
./build/bin/image_flow ops --in build/flight.iflow \
  --op 'frame delay_cs=30' \
  --op 'keyframe path=@plane frames=24 translate=-190,20 rotate=-10 scale=0.7 pivot=30,16 opacity=0.4 ease=in-out' \
  --op 'frame delay_cs=50' --delay-cs 5 --animate build/glide.gif
```

A keyframe starts at the current pose and captures the next N steps including
the endpoint. Translation is relative in parent pixels. Rotation is in degrees
and scale is a multiplier, both around the local pivot. Opacity is the target
value. Easing options are `linear`, `in`, `out` and `in-out`. Chain operations for
more segments. `--out` saves the final pose. Keep the script to edit the motion.

Delays are in hundredths of a second, from 1 to 65535. The default is 10.
`delay_cs` overrides `--delay-cs` per operation. `--loop-count 0` repeats forever.
Resize the canvas before animation. GIF uses up to 256 colors and RGB snapshots
on temporary storage, about three bytes per pixel per frame. Use an opaque
background for predictable colors.
