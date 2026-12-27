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

## Reproduce the study

Use Python 3.10 or newer with Pillow and WebP support. To replay one of the
published records without calling a model, run the following from the checkout.

```sh
python3 -m benchmarks.refine_review benchmarks/runs/print-lab/tiger/refined.json build/tiger --project
```

The [Print Lab](../benchmarks/runs/print-lab/) uses five matched briefs.
The following commands run fresh artists. These calls can be expensive.
Run the first four commands once per subject, substituting `tiger`,
`hummingbird`, `reef`, `astronaut` or `violin`. The gallery export can also
take a list via `--subjects` when only some briefs have been completed.

```sh
python3 -m benchmarks.study build/trial tiger solo --live
python3 -m benchmarks.study build/trial tiger team --live
python3 -m benchmarks.refine build/trial/tiger/refined --subject tiger --live
python3 -m benchmarks.print_jury build/trial tiger --live
python3 -m benchmarks.print_gallery build/trial build/gallery --subjects tiger
```

The solo artist and the original team work through four stages. The refinement
team completes three generations. Agents receive per-turn targets. The budget
comparison admits whole rounds after measuring their cost, including planning,
voting, cached input and failed replies. Running the study spends tokens beyond
the comparison thresholds to produce the full-run prints. Separate evaluation
panels see anonymous prints in rotated order and do not count toward drawing
costs. Each panel is five new sessions. The exporter checks their votes, the
session records and re-rendered pixels before copying any results for that subject.

The notebook also accepts `--panels` followed by one or more `panel.json`
files. This carries examples of what the blind juries preferred across methods,
even when another workflow won. Use `--memory` on a new refinement run to pass
these examples and your own choices to the coordinator.
