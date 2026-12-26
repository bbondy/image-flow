"""Planning and independent visual reviews for an image-flow studio. No model calls."""

import argparse
from copy import deepcopy
import json
import math
import sys

from tools.ensemble import team


def opportunities(board, author, choices, neighbors=()):
    """Rank only roles the artist actually offered. Include outstanding public plans."""
    art = board["profiles"][author]
    others = board["intentions"] | board["deliveries"]
    nearby = [others[p]["role"] for p in neighbors if p in others and others[p].get("visible", 1) > 0]
    offers = []
    for role in dict.fromkeys(choices):
        supply = board["supply"].get(role, {})
        gap = supply.get("shortage", 0) - supply.get("surplus", 0)
        repeats = nearby.count(role)
        match = role in art["specialties"]
        offers.append(
            dict(
                role=role,
                gap=gap,
                repeats=repeats,
                specialist=match,
                score=gap - 2 * repeats + 0.25 * match,
            )
        )
    return sorted(offers, key=lambda offer: -offer["score"])


def mentors(board, role, knowledge):
    """Look up specialists and current, role-tagged techniques with review histories."""

    def confidence(score):
        return score.get("confidence", 0.5)

    artists = [
        dict(
            author=author,
            style=p["style"],
            preferences=p["preferences"],
            confidence=confidence(board["reputation"].get(author, {})),
        )
        for author, p in board["profiles"].items()
        if role in p["specialties"]
    ]
    recipes = []
    for recipe in knowledge.values():
        if recipe["kind"] == "technique" and recipe.get("role") == role:
            votes = board["techniques"].get(str(recipe["revision"]), {})
            recipes.append(
                dict(
                    id=recipe["id"],
                    revision=recipe["revision"],
                    why=recipe["why"],
                    limits=recipe["limits"],
                    confidence=confidence(votes),
                )
            )
    return dict(
        artists=sorted(artists, key=confidence, reverse=True),
        techniques=sorted(recipes, key=confidence, reverse=True),
    )


def propose(
    project, author, path, choices, why, *, neighbors=(), expect, publish=False, technique=None, ideas=()
):
    snapshot = team(project, action="studio", expect=expect)
    board = snapshot["studio"]
    ranked = opportunities(board, author, choices, neighbors)
    if not ranked:
        raise ValueError("Offer at least one role")
    role = ranked[0]["role"]
    suggestions = mentors(board, role, team(project, expect=expect)["knowledge"])
    intent = dict(kind="intend", path=path, role=role, why=why)
    if ideas:
        intent["ideas"] = list(ideas)
    if technique is not None:
        intent["technique"] = technique
    if publish:
        snapshot = team(project, action="studio", expect=expect, author=author, event=intent)
    return dict(version=snapshot["version"], intent=intent, ranked=ranked, **suggestions)


def legibility(comparison, brief):
    """Guard the supplied subjects as well as existing visibility protections."""
    before = comparison["without"]["visibility"]
    after = comparison["with"]["visibility"]
    losses = {p: v - after[p] for p, v in before.items() if p != comparison["path"] and after[p] < v}
    largest = max(losses.values(), default=0)
    return dict(accept=largest <= brief.get("max_loss", 0), score=-sum(losses.values()), losses=losses)


def composition(comparison, brief):
    """Prefer the requested contrast center. Flat scenes supply no evidence for balance."""
    target = brief.get("center", [0.5, 0.5])

    def distance(view):
        center = view["edge_center"]
        return 0 if center is None else math.dist(center, target)

    gain = distance(comparison["without"]) - distance(comparison["with"])
    return dict(accept=gain >= -brief.get("max_drift", 1.5), score=gain, drift=-gain)


def distinctness(comparison, brief):
    """Ignore redundant ink, then reward roles still missing in the omitted view."""
    pixels = comparison["impact"]["changed_pixels"]
    before = comparison["without"]["supply"]
    after = comparison["with"]["supply"]
    gain = sum(before[k]["shortage"] - v["shortage"] for k, v in after.items())
    return dict(
        accept=pixels >= brief.get("min_pixels", 1), score=gain, pixels=pixels, shortage_reduction=gain
    )


CRITICS = dict(legibility=legibility, composition=composition, distinctness=distinctness)


def critique(pair, brief, critics=None):
    panel = CRITICS if critics is None else critics
    if not panel or not 0 <= brief.get("max_loss", 0) <= 1 or brief.get("min_pixels", 1) < 1:
        raise ValueError("Expected critics, max_loss in 0..1 and a positive minimum pixel count")
    votes = {name: judge(deepcopy(pair), deepcopy(brief)) for name, judge in panel.items()}
    accepted = all(v["accept"] for v in votes.values())
    score = sum(v["score"] for v in votes.values())
    if not math.isfinite(score):
        raise ValueError("Non-finite critic score")
    return dict(accepted=accepted, score=score, votes=votes, comparison=pair)


def audition(project, author, choices, brief, *, expect, critics=None):
    """Compare proposed layers against their own omission. Never write during review."""
    if not 1 <= len(choices) <= 8:
        raise ValueError("Expected one to eight alternatives")
    reviews = []
    for ops in choices:
        try:
            trial = team(
                project,
                action="counterfactual",
                expect=expect,
                author=author,
                path=brief["path"],
                watch=brief.get("watch", []),
                ops=ops,
            )
        except RuntimeError as exc:
            if "Stale version" in str(exc):
                raise
            reviews.append(dict(accepted=False, error=str(exc).strip()))
            continue
        reviews.append(critique(trial["comparison"], brief, critics))
    return reviews


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--project", required=True)
    parser.add_argument("action", choices=["propose", "audition"])
    args = parser.parse_args()
    request = json.load(sys.stdin)
    if args.action == "propose":
        result = propose(args.project, **request)
    else:
        result = audition(
            args.project, request["author"], request["choices"], request["brief"], expect=request["expect"]
        )
    print(json.dumps(result, allow_nan=False))
