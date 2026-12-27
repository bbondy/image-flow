# Refining a print

Build Image Flow with `make`. Use a Python environment with Pillow. Live runs call
the signed-in Codex CLI repeatedly and consume model usage. Keep the private
working directory outside the published gallery.

```sh
python3 -m benchmarks.refine build/print --brief brief.txt --live
python3 -m benchmarks.refine_review build/print/record.json build/review --project
python3 -m benchmarks.art_memory build/memory.json build/print/record.json
python3 -m benchmarks.refine build/next --brief next.txt --memory build/memory.json --live
```

The first command also accepts `--subject tiger` in place of a brief file. Choose
one to ten generations with `--generations` (default three). Repeating an identical
command reuses completed calls. Keep one process per working directory. The
offline review reconstructs independent branches from the public JSON, checks
ancestry and ballots, and optionally creates `studio.iflow`. Open the project
with Image Flow to inspect all five proposals per generation and their votes.

## What happens between votes

1. A coordinator sets common attachment points for the subject and focal detail.
   It assigns five distinct visual directions. Artists draw four layers from
   back to front using [compact shapes](agents.md).
2. Each artist gets their own full render and a 2× crop, names a visible
   problem and submits a correction. Unchanged renders are rejected.
3. Five other agents see anonymous prints and crops in balanced order. Their
   specialties are anatomy, lighting, composition, craft and narrative.
   Each ranks the whole prints, picks a favorite for each layer and suggests
   a specific repair. Plurality wins, then lowest rank sum, then seeded order.
4. The three highest ranked prints each start a branch. Two further branches
   use layer votes among these three. Before mixing, the renderer checks that
   at least 55% of opaque focal pixels overlap the body and less than 35% are
   covered by the foreground. A failed test keeps the original subject stack.
   This check catches displacement and occlusion. Color, lighting and artistic
   fit still need judgment. Artists see the composite before integrating it.
5. A margin of one vote or less gives the next draft 140 extra target tokens.
   Agreement by three critics about a weak layer gives each correction 100
   extra. The coordinator sees the preceding critiques and starting images.
   The third and later generations allow longer finishing passes.

The notebook retains recent techniques and repairs endorsed by critics who
backed the winner, a tally of trouble spots and optional human feedback.
Add `--preferences votes.json` to the memory command to include exported choices.
Inspect the JSON before sharing it. The coordinator reads it on the next run.
Run `python3 -m benchmarks.test_refine` for the offline Pillow checks.
