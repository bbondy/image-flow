# Print Lab

Open [index.html](index.html) from a local checkout. Keep the subject folders,
`prints.js` and `gallery.js` together. No server or model calls are required.
Choose a subject, compare anonymous prints and pick one to reveal the artists.
Explore the process archive for all 175 team proposals and 20 solo stages,
including the losing designs. Each refinement proposal has a before and after.

[How the artists work](../../../docs/refinement.md) · [Run the study](../../../docs/refinement.md#reproduce-the-study)

<details>
<summary>Results and limitations · contains spoilers</summary>

Five separate critics ranked the three workflows per subject and comparison.
All 50 first choices went to the solo artist. The table shows how many of five
critics placed the refinement team above the original team.

| Subject | Common limits | Full runs |
|---|---:|---:|
| [Mechanical hummingbird](hummingbird/panel.json) | 2 | 4 |
| [Tiger](tiger/panel.json) | 5 | 5 |
| [Astronaut](astronaut/panel.json) | 5 | 2 |
| [Reef](reef/panel.json) | 2 | 4 |
| [Violin maker](violin/panel.json) | 2 | 4 |

The common limits were 20,000 output and 900,000 total tokens. We selected the
last completed round within both ceilings. Differences in context size, retries
and round length leave different amounts unused. The separate full-run
comparison includes every round. The panels evaluated the original PNGs.
The gallery uses lossless WebP copies verified against their decoded pixels.

The solo artist and original team used the same flat palette. The refinement
team had additional drawing tools, a shared layout, different review stages
and three generations. Two coordinators (astronaut and violin maker) received
notes from the first generation of the hummingbird and tiger runs. Each workflow
ran once per subject. Voters were independent sessions from the same model
family. Their preferences are evidence about these prints, with limited scope
for generalization to people or to particular design changes.

</details>

To retain your choices, click **Export preferences**. The file includes the
subject, mode, selected workflow and your optional notes. Votes stay local.
To build a coordinator notebook, run this from the repository root with your
export in the current directory.

```sh
python3 -m benchmarks.art_memory build/print-notes.json \
  benchmarks/runs/print-lab/*/refined.json \
  --panels benchmarks/runs/print-lab/*/panel.json --preferences votes.json
```
