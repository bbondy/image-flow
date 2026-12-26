# Thirty edits to a finished print

Open [index.html](index.html) locally to drag between versions. Select any
of the 30 thumbnails to see the change up close and read the curator's notes.

[![The selected print, with warm reflections below the sailboat and a bright lantern on shore](evolved.png)](evolved.png)

The [original solo print](../atelier/solo.png) had 715 shapes. The curator
kept two proposals, bringing it to 743.

| Entry | Change |
| --- | --- |
| 9 | Fifteen shapes break the sailboat's ivory and coral reflection into ripples. |
| 17 | A larger lantern, a glint and warm highlights make the traveler easier to see. The artist replaced five shapes with eighteen. |

The other 28 artists all proposed a starry spout. [Entry 7](spray.png)
was the curator's favorite spout. When it saw the complete prints, the
curator preferred the open sky above the whale.

## How the choice was made

Each artist received the same image, drawing data and brief, with a
different entry number. No one saw another proposal or had an assigned
region. Each could propose one idea with up to 20 new shapes. We allowed
up to 835 shapes in this experiment, lifting the earlier study's 720
limit so the nearly finished drawing had room for changes.

One curator saw the original and six alternatives at a time, without
the artists' explanations. Seven entries advanced. The curator chose
three to try together, then compared all eight combinations, including
the original. The winning pair was applied as two separate edits to
the original layers in the replay project.

The run took about four minutes with three artists working at once
and the curator reviewing batches as they finished. It used 1,501,733
input tokens (483,331 cached) and 18,633 output tokens. That excludes
the cost of making the original. One curator's preference is the only
quality judgment measured here.

## Replay

After [building image-flow](../../../docs/build.md), run from the repository root.

```sh
python3 -m benchmarks.evolution --projects build/ferry-edits
```

This recreates the layered project and local gallery in a new directory
from [the original drawing](../atelier/drawings.json) and [the proposals
and ballots](record.json). Replay uses no model calls. Add `--live` with
a fresh directory to send the print and its drawing data to 30 Codex
sessions and the rendered choices to one curator.
