# SPDX-License-Identifier: MIT
"""A course's out-of-bounds lines: the site recipe's "out_of_bounds" list, as lines of the layout in local metres.

    "out_of_bounds": [
      {"id": "Property", "from": "course_boundary"},
      {"id": "Hole17Edge", "outline_lonlat": [[lon, lat], ...], "holes": [17]},
      {"id": "HousePlot", "outline_lonlat": [[lon, lat], ...], "side": "out"}
    ]

Each entry becomes {"id", "holes", "side", "outline_m"} in the layout's "out_of_bounds". "from": "course_boundary"
takes the map's course boundary (the property line); "outline_lonlat" gives a line of its own. A line without holes
is played on every hole; one with holes (published numbers) is a local rule of those holes only, and a ball is in
bounds on a hole only when every line played on it agrees. side "in" (the default) puts in bounds inside the line;
"out" puts out of bounds inside it, as for a house plot within the property.

The editor places each line as an out-of-bounds actor (AOpenGolfOutOfBounds, PlaceOutOfBounds.py) with white stakes
along it; the author reshapes it by eye, and SaveCourseCorrections.py keeps the changes under corrections.json
"out_of_bounds". A layout without lines leaves the course's own boundary (boundary_m) to judge out of bounds.
This module has no GIS or editor dependency.

A course prepared before its recipe had lines gets them without preparing the site again, which would fetch the map
anew and could move every other feature:

    python course_bounds.py refresh Assets/Data/CourseDesign/HunterRanch.json

rewrites the committed layout beside the recipe (HunterRanch/source_layout.json) with the recipe's lines, as the
prepare step would. Only lines that follow the course boundary can be made this way.
"""
import argparse
import json
import math
import os
from pathlib import Path
import re
import tempfile

SIDES = ("in", "out")
FROM_COURSE_BOUNDARY = "course_boundary"
# A surveyed line keeps its shape within this; points closer to the line than this are dropped.
SIMPLIFY_M = 1.0
# A line's id names its actor, OutOfBounds_<id> (asset_naming.out_of_bounds), so it is one PascalCase segment.
LINE_ID = re.compile(r"[A-Z][A-Za-z0-9]*")


def _point(value, name):
    if not (isinstance(value, (list, tuple)) and len(value) == 2 and all(isinstance(v, (int, float)) and math.isfinite(v) for v in value)):
        raise ValueError(f"{name} must be an [x, y] point, not {value!r}")
    return [float(value[0]), float(value[1])]


def _holes(value, name):
    if value is None:
        return []
    if not isinstance(value, (list, tuple)) or not all(isinstance(n, int) and not isinstance(n, bool) and n >= 1 for n in value):
        raise ValueError(f"{name} holes must list published hole numbers from 1, not {value!r}")
    return sorted(set(value))


def _side(value, name):
    side = value or "in"
    if side not in SIDES:
        raise ValueError(f"{name} side must be one of {SIDES}, not {value!r}")
    return side


def line(line_id, value, base=None):
    """The out-of-bounds line line_id, from value over base (the layout's line of that id, if any): value may change
    any of outline_m, holes and side; base supplies the rest."""
    if not isinstance(line_id, str) or not LINE_ID.fullmatch(line_id):
        raise ValueError(f"Out-of-bounds line id {line_id!r} must be PascalCase letters and digits, such as Hole17Edge")
    if not isinstance(value, dict):
        raise ValueError(f"Out-of-bounds line {line_id} needs an outline_m")
    merged = {**(base or {}), **value}
    outline = merged.get("outline_m")
    if not isinstance(outline, (list, tuple)) or len(outline) < 3:
        raise ValueError(f"Out-of-bounds line {line_id} needs an outline_m of at least 3 points")
    return {"id": line_id, "holes": _holes(merged.get("holes"), line_id), "side": _side(merged.get("side"), line_id),
            "outline_m": [_point(p, f"{line_id} outline_m") for p in outline]}


def _distance_to_segment(p, a, b):
    ax, ay = b[0] - a[0], b[1] - a[1]
    length = ax * ax + ay * ay
    t = 0.0 if length == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * ax + (p[1] - a[1]) * ay) / length))
    return math.dist(p, (a[0] + ax * t, a[1] + ay * t))


def _simplify_chain(points, tolerance):
    """Douglas-Peucker on an open chain; keeps both ends."""
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        first, last = stack.pop()
        far, index = 0.0, None
        for i in range(first + 1, last):
            d = _distance_to_segment(points[i], points[first], points[last])
            if d > far:
                far, index = d, i
        if index is not None and far > tolerance:
            keep[index] = True
            stack += [(first, index), (index, last)]
    return [p for p, k in zip(points, keep) if k]


def simplify_ring(points, tolerance=SIMPLIFY_M):
    """A closed outline with the points within tolerance of the line through their neighbours dropped. It is split
    at its first point and the point farthest from it, so both halves keep their ends."""
    ring = [list(p) for i, p in enumerate(points) if i == 0 or math.dist(p, points[i - 1]) > 1e-9]
    if len(ring) > 1 and math.dist(ring[0], ring[-1]) <= 1e-9:
        ring.pop()
    if len(ring) <= 3:
        return ring
    far = max(range(len(ring)), key=lambda i: math.dist(ring[0], ring[i]))
    half_a = _simplify_chain(ring[:far + 1], tolerance)
    half_b = _simplify_chain(ring[far:] + [ring[0]], tolerance)
    simple = half_a[:-1] + half_b[:-1]
    return simple if len(simple) >= 3 else ring


def lines(config, local, course_boundary):
    """The layout's out-of-bounds lines from the recipe config: local turns [lon, lat] points into local metres, and
    course_boundary is the map's course boundary in local metres (empty when the map has none)."""
    result, seen = [], set()
    for entry in config.get("out_of_bounds", []):
        line_id = entry.get("id") if isinstance(entry, dict) else None
        if not isinstance(line_id, str) or not LINE_ID.fullmatch(line_id) or line_id in seen:
            raise ValueError(f"Every out-of-bounds line needs its own PascalCase id, not {line_id!r}")
        seen.add(line_id)
        if entry.get("from") == FROM_COURSE_BOUNDARY:
            if not course_boundary:
                raise ValueError(f"Out-of-bounds line {line_id} follows the course boundary, which the map does not have")
            outline = course_boundary
        elif entry.get("from") is None and entry.get("outline_lonlat"):
            outline = local(entry["outline_lonlat"])
        else:
            raise ValueError(f"Out-of-bounds line {line_id} needs \"from\": \"{FROM_COURSE_BOUNDARY}\" or an outline_lonlat")
        outline = [[round(x, 3), round(y, 3)] for x, y in simplify_ring(outline)]
        result.append(line(line_id, {"outline_m": outline, "holes": entry.get("holes"), "side": entry.get("side")}))
    return result


def refreshed(config, layout):
    """layout with its out-of-bounds lines made again from the recipe config, everything else as it was. The lines must
    follow the course boundary, and the layout's boundary_m must be that boundary, not a trial area; any other line
    needs the prepare step, which can project outline_lonlat."""
    if config.get("trial_boundary_lonlat"):
        raise ValueError("The recipe's trial area replaced the course boundary in the layout; prepare the site again")
    own = [entry.get("id") for entry in config.get("out_of_bounds", [])
           if not isinstance(entry, dict) or entry.get("from") != FROM_COURSE_BOUNDARY]
    if own:
        raise ValueError(f"Out-of-bounds lines {own} need the prepare step (prepare_course_site.py) to place their outlines")

    def unprojected(points):
        raise ValueError("Only the prepare step can project outline_lonlat")
    made = lines(config, unprojected, layout.get("boundary_m") or [])
    result = {}
    for key, value in layout.items():
        if key != "out_of_bounds":
            result[key] = value
        if key == "play_area_m" and made:
            result["out_of_bounds"] = made  # Where the prepare step writes them.
    if made and "out_of_bounds" not in result:
        result["out_of_bounds"] = made
    return result


def refresh(recipe_path):
    """Rewrites the committed layout beside the recipe at recipe_path with the recipe's out-of-bounds lines, as compact
    as the prepare step writes it; returns the layout's path."""
    recipe_path = Path(recipe_path)
    target = recipe_path.with_suffix("") / "source_layout.json"
    layout = refreshed(json.loads(recipe_path.read_text(encoding="utf-8")), json.loads(target.read_text(encoding="utf-8")))
    handle, temp = tempfile.mkstemp(dir=target.parent, prefix=".source_layout.json.", suffix=".tmp")
    try:
        with os.fdopen(handle, "w", encoding="utf-8") as file:
            file.write(json.dumps(layout))
        os.replace(temp, target)
    except BaseException:
        os.unlink(temp)
        raise
    return target


def contains(outline, point):
    """Whether point lies inside the closed outline (even-odd rule)."""
    x, y = point
    inside = False
    for (ax, ay), (bx, by) in zip(outline, outline[1:] + outline[:1]):
        if (ay > y) != (by > y) and x < ax + (y - ay) * (bx - ax) / (by - ay):
            inside = not inside
    return inside


def distance_to_outline(outline, point):
    return min(_distance_to_segment(point, a, b) for a, b in zip(outline, outline[1:] + outline[:1]))


def out_of_bounds(layout_lines, hole_number, point, radius=0.0):
    """Whether a ball of radius at point (local metres) is out of bounds on hole_number by layout_lines, as the game
    judges it (AOpenGolfOutOfBounds::IsOutOfBounds): only when the whole ball is past a line played on the hole.
    None when no line is played on it."""
    played = [ln for ln in layout_lines if not ln["holes"] or hole_number in ln["holes"]]
    if not played:
        return None
    for ln in played:
        past = contains(ln["outline_m"], point) == (ln["side"] == "out")
        if past and distance_to_outline(ln["outline_m"], point) > radius:
            return True
    return False


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("refresh", help="Make a committed layout's out-of-bounds lines from its recipe")
    command.add_argument("recipe", type=Path, help="The site recipe, such as Assets/Data/CourseDesign/HunterRanch.json")
    args = parser.parse_args(argv)
    target = refresh(args.recipe)
    found = json.loads(target.read_text(encoding="utf-8")).get("out_of_bounds", [])
    print(f"{target}: out-of-bounds lines {[ln['id'] for ln in found] or 'none'}")


if __name__ == "__main__":
    main()
