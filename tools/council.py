"""Bounded peer review for trusted local policies sharing an image-flow project."""

from copy import deepcopy
from tools.ensemble import team


def negotiate(project, offers, critics, *, expect, rounds=8, publish=False):
    """Artists pre-authorize ranked alternatives. Reviewers can veto, never rewrite them.

    Each critic receives an isolated copy of a round and returns None (consent)
    or (part index, reason). Rejecting the last choice ends the negotiation.
    Publishing records critiques as signals, even if no drawing is accepted.
    """
    if not 1 <= len(offers) <= 12 or not 1 <= rounds <= 32:
        raise ValueError("Expected 1..12 offers and 1..32 rounds")
    choices = [0] * len(offers)
    version = expect
    transcript = []
    for step in range(rounds):
        parts = [dict(o["choices"][i], author=o["author"]) for o, i in zip(offers, choices)]
        result = team(project, action="merge", parts=parts, expect=version)
        view = dict(parts=parts, choices=choices[:], preview=result, round=step, history=transcript)
        objections = []
        for reviewer, policy in critics.items():
            objection = policy(deepcopy(view))
            if objection is None:
                continue
            i, reason = objection
            if type(i) is not int or not 0 <= i < len(parts) or not isinstance(reason, str) or not reason:
                raise ValueError("Invalid critique")
            objections.append(dict(reviewer=reviewer, part=i, why=reason))
        record = dict(
            kind="review",
            round=step,
            choices=choices[:],
            authors=[p["author"] for p in parts],
            reviewers=list(critics),
            reasons=[p["why"] for p in parts],
            objections=objections,
            conflict=result.get("conflict"),
            error=result.get("error"),
        )
        transcript.append(record)
        if publish:
            version = team(project, action="signal", author="council", expect=version, signal=record)[
                "version"
            ]
        if not objections and result["ok"]:
            if publish:
                result = team(project, action="merge", expect=version, parts=parts, apply=True)
            return dict(accepted=result["ok"], transcript=transcript, result=result, parts=parts)
        rejects = {o["part"] for o in objections}
        if not rejects:
            # Let a participant in the failing subset try an alternative.
            for i in reversed(result["conflict"]["parts"]):
                if choices[i] + 1 < len(offers[i]["choices"]):
                    rejects.add(i)
                    break
        if not rejects or any(choices[i] + 1 >= len(offers[i]["choices"]) for i in rejects):
            break
        for i in rejects:
            choices[i] += 1
    return dict(accepted=False, transcript=transcript, result=result, parts=parts)


def lookout(view, *, margin=0.05, distance=12):
    """Habitat policy. Find a low-margin decision and test nearby placements before it fails."""
    for key, check in view["checks"].items():
        if "visible" not in check:
            continue
        rule = view["knowledge"][key]["check"]
        path = rule["path"]
        owner = view["document"].get("rules", {}).get(path, {}).get("owner", {})
        if owner.get("agent") != view["author"] or check["visible"] >= min(1, rule["minimum"] + margin):
            continue
        node = next(n for n in view["document"]["root"]["children"] if n["selector"] == path)
        x, y = node["offset"]
        choices = [
            [dict(action="set-layer", path=path, offset=[x + dx, y + dy])]
            for dx, dy in [(distance, 0), (-distance, 0), (0, distance), (0, -distance)]
        ]
        return dict(choices=choices, improve=key, memory=dict(reason=view["knowledge"][key]["why"]))
    return {}
