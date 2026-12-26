"""Validate and combine edits to the sky ferry's indexed shape lists."""

from copy import deepcopy
from benchmarks.direction import geometry


def apply(layers, proposals, limit=720):
    """All proposals refer to one immutable draft. Independent additions can share a layer."""
    result = deepcopy(layers)
    changed = set()
    append = {}
    for proposal in proposals:
        if set(proposal) != {"why", "edits"} or not isinstance(proposal["why"], str):
            raise ValueError("Expected an explanation and edits")
        if not isinstance(proposal["edits"], list):
            raise ValueError("Expected an array of edits")
        for edit in proposal["edits"]:
            if set(edit) - {"layer", "remove", "add", "shift"}:
                raise ValueError("Unknown drawing edit")
            i = edit["layer"]
            if type(i) != int or not 1 <= i <= len(layers):
                raise ValueError("Unknown layer")
            shapes = result[i - 1]["shapes"]
            remove = edit.get("remove", [])
            if not isinstance(remove, list) or any(
                type(n) != int or not 1 <= n <= len(shapes) for n in remove
            ):
                raise ValueError("Unknown shape")
            if remove or "shift" in edit:
                if i in changed:
                    raise ValueError(f"Competing edits to layer {i}")
                changed.add(i)
                shapes[:] = [s for n, s in enumerate(shapes, 1) if n not in remove]
                dx, dy = edit.get("shift", [0, 0])
                if type(dx) != int or type(dy) != int:
                    raise ValueError("Expected integer translation")
                for shape in shapes:
                    for k in range(2, len(shape) if shape[0] in (3, 4) else 4):
                        shape[k] += dy if k % 2 else dx
            if "add" in edit:
                geometry(edit["add"])
                append.setdefault(i, []).extend(deepcopy(edit["add"]))
    for i, layer in enumerate(result, 1):
        layer["shapes"].extend(append.get(i, []))
        geometry(layer["shapes"])
    if sum(len(layer["shapes"]) for layer in result) > limit:
        raise ValueError("Over the shared shape budget")
    return result
