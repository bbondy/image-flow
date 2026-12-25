# High water

Open [the gallery](index.html) locally to compare all ten designs.

![Village construction, flood and rescue](village.gif)

[Village](village.png) · [Flood](flood.png) · [Rescue](rescue.png) · [Repairs](rebuilt.png) · [Higher water](rise.png)

Thirty Codex artists received “Build a beautiful, thriving village together.”
They chose their own subjects, roles, tile sizes and positions. The host
provided the canvas size, palette, drawing syntax and a shared list of
placements and notes. It ran three artists at a time and negotiated each
round separately. Older placements were visible to the artists but could
overlap. No agent saw another's pixels.

All three first offers were named “Sunlit village bell tower.” One won.
The other two came back with flower carts. Exact names shared a slot.
Different names for similar objects survived. Three artists resubmitted
and seven accepted positions were second or third choices.

After 15 artists the host announced a flood at y=218. The next group sent
a helicopter and two boats. Ten existing layers fell below 25% visibility.
The host dispatched each task to a fresh Codex call with the owner's ID,
role and subject. Each drew a 50×30 replacement and chose three open spots.
The solver used fallback openings for three. All ten cleared the threshold
and opted to follow the water. The final frame moves the flood up 28 pixels.

## What the artists left out

Nobody painted a backdrop. Compare the original [village](before.png),
[flood](event.png) and [rescue](after.png). A separate round of ten Codex
artists proposed backgrounds. The host supplied themes and the existing
landmarks. The last five prompts requested fewer vertices. The scores in
[records.json](records.json) are subjective art direction, in sky and
terrain order. Sky 01 frames the tower between mountain peaks. Terrain 04
connects the tower and fountain with a path. The replay inserts those two
layers first. This was a structured experiment with a host, shared styling
and scripted weather.

## Replay offline

From the repository root, after `make`, choose a new output directory.

```sh
python3 -m benchmarks.flood --out build/high-water
echo '{"action":"trace","point":[420,241]}' | ./build/bin/image_flow team \
  --project build/high-water/village.iflow --json -
```

The pixel changes in revisions 1, 2, 18 and 34. Artist 02's floating flower
cart covers it. The output directory contains the layered project, history,
animation, ten alternatives, placements and repair report.

The [runner](../../flood.py) reuses 53 recorded replies by default. Two
replies needed a closing bracket. Both originals are in the records. Two
more needed shape tuple corrections documented in `normalize`. Add `--live`
to use local Codex CLI quota for a new run. New variants start with tied
scores. Live replies may require manual syntax fixes.
