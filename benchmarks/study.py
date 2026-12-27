"""Matched drawing briefs and baseline schedules for the refinement study."""

import argparse
from pathlib import Path

from benchmarks import five, five_solo

SUBJECTS = {
    "hummingbird": "A mechanical hummingbird hovering at a single luminous blossom. Show a jeweled eye, translucent wings, and exposed clockwork meshing inside its breast.",
    "tiger": "A tiger emerging from dense tropical foliage. Its luminous gaze meets ours through overlapping rain-wet leaves. Give the stripes real anatomical flow.",
    "astronaut": "An astronaut repairing a spacecraft above a curving planet. Show the visor reflecting the work, an articulated glove gripping a tool and a tiny shower of sparks.",
    "reef": "An elaborate underwater coral ecosystem. A brilliantly patterned reef fish weaves through branching corals. Include a tiny hidden creature, air bubbles and shafts of sunlight.",
    "violin": "An intimate portrait of an elderly violin maker in their workshop. Capture the expressive face, hands and warm varnish of a violin being carefully inspected in window light.",
}
OUTPUT_LIMIT = 20000
TOTAL_LIMIT = 900000
TARGETS = {"solo": (1800, 5100, 3900, 2800), "team": (420, 800, 590, 430)}


def brief(subject):
    return (
        "Create an original gallery-quality art print, without lettering or borders. "
        + SUBJECTS[subject]
        + " Make the focal point unmistakable at thumbnail size. "
        "Use a purposeful composition, expressive lighting and exquisite details that reward close inspection."
    )


def baseline(folder, subject, arm):
    # Preserve the original four stages and both role structures. Each invocation
    # runs in its own process so session caches cannot cross arms or subjects.
    steps = [(name, task, target) for (name, task, _), target in zip(five.STEPS, TARGETS[arm])]
    (five.live if arm == "team" else five_solo.live)(folder / subject / arm, brief(subject), steps)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("subject", choices=SUBJECTS)
    parser.add_argument("arm", choices=TARGETS)
    parser.add_argument("--live", action="store_true", required=True)
    args = parser.parse_args()
    baseline(args.folder.resolve(), args.subject, args.arm)
