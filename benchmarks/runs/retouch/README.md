# The Firefly Express · Second pass

| Original | After 60 edits |
| --- | --- |
| [![Specialists’ print](../specialists/specialists.png)](../specialists/specialists.png) | [![Revised print](retouched.png)](retouched.png) |

Open [index.html](index.html) locally. **One edit** isolates a change.
Try edit 24 for the engine emblem or 42 for the wooded bend in the river.
**Discarded** shows alternatives against the print each artist received.
**Solo vs latest** compares with the [earlier solo print](../commons/solo.png).

Each round, three artists saw the same print and proposed three edits
apiece. A new director stayed for the whole pass. The director saw the
starting print and separate renders of each valid proposal. The runner
applied approved edits in proposal order, checking for conflicts and
rendering each step. Review happened before combining edits.

The 36 artists submitted 108 proposals. One had invalid geometry.
The director declined 44 and approved 63. The last three approvals
arrived in the same batch as edit 60 and stayed out of the print.

The final render changed 74,419 of 960,000 pixels. Only two edits
replaced individual shapes. Most artists added details to existing
layers. The pass used 20,606 output tokens and 1,628,575 input tokens,
including 1,121,414 cached tokens.

## Replay

After [building image-flow](../../../docs/build.md), run this in the
repository root with a new directory.

```sh
python3 -m benchmarks.retouch --projects build/second-pass
```

The [runner](../../retouch.py) rebuilds the editable project from the
[specialist print](../specialists/) and [recorded proposals](record.json).
The original occupies the first revision. Each accepted edit has its own
undo step. The gallery works offline.

Add `--live` in a new directory to send artwork, layer data and proposals
to the signed-in Codex CLI. It runs up to 24 rounds of four calls each
and stops after 60 visible edits.
