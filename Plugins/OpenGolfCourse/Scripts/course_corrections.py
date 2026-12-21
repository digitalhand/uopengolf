# SPDX-License-Identifier: MIT
"""Author corrections over a course layout prepared from public map data.

The prepared layout (source_layout.json) is rebuilt whenever the map data is fetched again. What an
author fixes by hand lives in a separate corrections file, keyed by hole number and map feature ID, so
a fresh import keeps every fix. Lengths are local metres. This module has no GIS dependency, so the
Unreal editor can use it too.

    {
      "holes": {"12": {"cup_m": [x, y], "tees_m": {"Red": [x, y]}, "aim_m": [[x, y]], "reviewed": "why"}},
      "regions": {"way/123": {"surface": "green", "outline_m": [[x, y], ...]}, "way/456": null},
      "water": {"way/789": {"outline_m": [[x, y], ...], "reviewed": "why"}},
      "out_of_bounds": {"Property": {"outline_m": [[x, y], ...]}, "Hole17Edge": {"holes": [17, 18]}, "Old": null},
      "features": {"author/green/1": {"surface": "green", "outline_m": [[x, y], ...], "note": "why"}}
    }

aim_m replaces the points between the tee and the green. A region or lake set to null is removed; an
unknown ID adds one. A lake's outline_m replaces its waterline (water_trace.py writes one from a line
traced over an aerial view). reviewed records that the remaining review notes were checked and accepted,
or why a lake was changed. A feature is a surface the map data lacks, such as a green nobody has mapped yet: the
prepare step adds it to the mapped ones before they are cleaned (course_layout.make_layout), so it gets a fringe ring
and the cup as a mapped one would; note says where its shape came from. An out-of-bounds line (course_bounds.py) keeps whatever of outline_m, holes and side the
correction leaves out; one set to null is removed, an unknown ID adds one.
"""
import copy
import json
import math
from pathlib import Path

import course_bounds

SURFACES = ("fairway", "tee", "fringe", "green", "bunker")
HOLE_POINT_KEYS = ("cup_m", "tees_m", "aim_m")
TOLERANCE_M = 0.05
AUTHOR_NOTE = "corrected by author"


def _point(value, name):
    if not (isinstance(value, (list, tuple)) and len(value) == 2 and all(isinstance(v, (int, float)) and math.isfinite(v) for v in value)):
        raise ValueError(f"{name} must be an [x, y] point in metres, not {value!r}")
    return [float(value[0]), float(value[1])]


def _points(values, name, minimum=0):
    if not isinstance(values, (list, tuple)) or len(values) < minimum:
        raise ValueError(f"{name} needs at least {minimum} points")
    return [_point(v, name) for v in values]


def _region(region_id, value):
    if not isinstance(value, dict) or value.get("surface") not in SURFACES:
        raise ValueError(f"Region {region_id} needs a surface from {SURFACES}")
    return {"id": region_id, "surface": value["surface"], "outline_m": _points(value.get("outline_m"), f"{region_id} outline_m", 3)}


def features(corrections):
    """The author's surfaces for the layout to add to the mapped ones, as {"id", "surface", "outline_m"}."""
    values = (corrections or {}).get("features", {})
    if not isinstance(values, dict):
        raise ValueError("Corrections features must map feature IDs to surfaces")
    return [_region(fid, value) for fid, value in values.items()]


def _lake(lake_id, value, base=None):
    if not isinstance(value, dict):
        raise ValueError(f"Lake {lake_id} needs an outline_m")
    lake = {k: v for k, v in (base or {}).items() if k != "outline_m"}
    return {**lake, "id": lake_id, "outline_m": _points(value.get("outline_m"), f"{lake_id} outline_m", 3)}


def _corrected_hole(hole, fix):
    result = copy.deepcopy(hole)
    if "cup_m" in fix:
        result["cup_m"] = _point(fix["cup_m"], f"hole {hole['number']} cup_m")
    if "tees_m" in fix:
        if not isinstance(fix["tees_m"], dict):
            raise ValueError(f"hole {hole['number']} tees_m must map tee names to points")
        result["tees_m"] = {**result.get("tees_m", {}),
                            **{name: _point(p, f"hole {hole['number']} tees_m {name}") for name, p in fix["tees_m"].items()}}
    if "aim_m" in fix:
        route = result["routing_m"]
        result["routing_m"] = [route[0], *_points(fix["aim_m"], f"hole {hole['number']} aim_m"), route[-1]]
    review = [] if fix.get("reviewed") else [note for note in result.get("review", []) if note != AUTHOR_NOTE]
    result["review"] = review + [AUTHOR_NOTE]
    return result


def load_json(path):
    """A JSON file read as UTF-8. Python's default on Windows is the ANSI code page, which turns a recipe's "José"
    into "JosÃ©" and carries it into the course's name."""
    return json.loads(Path(path).read_text(encoding="utf-8"))


def read(recipe):
    """The corrections file the recipe names, or None when it names none or the file is not written yet."""
    path = Path(recipe["corrections"]) if recipe.get("corrections") else None
    return load_json(path) if path and path.is_file() else None


def apply(layout, corrections):
    """A new layout with the corrections applied; the given layout is not changed."""
    result = copy.deepcopy(layout)
    if not corrections:
        return result
    numbers = {str(h["number"]) for h in result["holes"]}
    fixes = corrections.get("holes", {})
    unknown = sorted(set(fixes) - numbers, key=lambda n: (len(n), n))
    if unknown:
        raise ValueError(f"Corrections name hole {', '.join(unknown)}, which the layout does not have")
    result["holes"] = [_corrected_hole(h, fixes[str(h["number"])]) if str(h["number"]) in fixes else h for h in result["holes"]]
    region_fixes = corrections.get("regions", {})
    existing = {r["id"] for r in result["regions"]}
    kept = [r if r["id"] not in region_fixes else _region(r["id"], region_fixes[r["id"]])
            for r in result["regions"] if not (r["id"] in region_fixes and region_fixes[r["id"]] is None)]
    added = [_region(rid, value) for rid, value in region_fixes.items() if rid not in existing and value is not None]
    result["regions"] = kept + added
    water_fixes = corrections.get("water", {})
    lakes = result.get("water", [])
    existing = {lake["id"] for lake in lakes}
    kept = [lake if lake["id"] not in water_fixes else _lake(lake["id"], water_fixes[lake["id"]], lake)
            for lake in lakes if not (lake["id"] in water_fixes and water_fixes[lake["id"]] is None)]
    added = [_lake(lid, value) for lid, value in water_fixes.items() if lid not in existing and value is not None]
    if water_fixes or "water" in result:
        result["water"] = kept + added
    bounds_fixes = corrections.get("out_of_bounds", {})
    lines = result.get("out_of_bounds", [])
    existing = {ln["id"] for ln in lines}
    kept = [ln if ln["id"] not in bounds_fixes else course_bounds.line(ln["id"], bounds_fixes[ln["id"]], ln)
            for ln in lines if not (ln["id"] in bounds_fixes and bounds_fixes[ln["id"]] is None)]
    added = [course_bounds.line(lid, value) for lid, value in bounds_fixes.items() if lid not in existing and value is not None]
    if bounds_fixes or "out_of_bounds" in result:
        result["out_of_bounds"] = kept + added
    return result


def _moved(a, b):
    return math.dist(a, b) > TOLERANCE_M


def _hole_changes(source, placed):
    changes = {}
    if _moved(placed["cup_m"], source["cup_m"]):
        changes["cup_m"] = placed["cup_m"]
    tees = {name: p for name, p in placed["tees_m"].items() if name not in source["tees_m"] or _moved(p, source["tees_m"][name])}
    if tees:
        changes["tees_m"] = tees
    aim = source["routing_m"][1:-1]
    if len(aim) != len(placed["aim_m"]) or any(_moved(a, b) for a, b in zip(aim, placed["aim_m"])):
        changes["aim_m"] = placed["aim_m"]
    return changes


def _outline_changed(a, b):
    return len(a) != len(b) or any(_moved(p, q) for p, q in zip(a, b))


def _bounds_changes(source, placed):
    changes = {}
    if source is None or _outline_changed(source["outline_m"], placed["outline_m"]):
        changes["outline_m"] = placed["outline_m"]
    for key in ("holes", "side"):
        if source is None or source[key] != placed[key]:
            changes[key] = placed[key]
    return changes


def capture(source_layout, placed_holes, placed_regions, previous=None, placed_bounds=None):
    """Corrections that turn source_layout into what the author placed in the editor.

    placed_holes lists {"number", "cup_m", "tees_m", "aim_m"} as saved in the course; placed_regions lists
    the terrain's {"id", "surface", "outline_m"}; placed_bounds lists the level's out-of-bounds lines as
    {"id", "holes", "side", "outline_m"}, or is None to keep the previous ones. Point corrections are
    recomputed from what was placed; other notes in previous corrections, such as reviewed, are kept.
    """
    result = copy.deepcopy(previous) if previous else {}
    holes = {number: {k: v for k, v in fix.items() if k not in HOLE_POINT_KEYS}
             for number, fix in result.get("holes", {}).items()}
    by_number = {h["number"]: h for h in source_layout["holes"]}
    for placed in placed_holes:
        changes = _hole_changes(by_number[placed["number"]], placed)
        if changes:
            holes[str(placed["number"])] = {**holes.get(str(placed["number"]), {}), **changes}
    result["holes"] = {number: fix for number, fix in holes.items() if fix}
    # Mapped rough and the bare ground beside it (course_layout.shape_with_rough) are reshaped in the map and prepared
    # again, never corrected here.
    source_regions = {r["id"]: r for r in source_layout["regions"] if r["surface"] in SURFACES}
    placed_by_id = {r["id"]: r for r in placed_regions if r["surface"] in SURFACES}
    regions = {rid: None for rid in source_regions if rid not in placed_by_id}
    for rid, region in placed_by_id.items():
        source = source_regions.get(rid)
        if source is None or source["surface"] != region["surface"] or _outline_changed(source["outline_m"], region["outline_m"]):
            regions[rid] = {"surface": region["surface"], "outline_m": region["outline_m"]}
    result["regions"] = regions
    if placed_bounds is not None:
        source_lines = {ln["id"]: course_bounds.line(ln["id"], ln) for ln in source_layout.get("out_of_bounds", [])}
        placed_by_id = {ln["id"]: course_bounds.line(ln["id"], ln) for ln in placed_bounds}
        bounds = {lid: None for lid in source_lines if lid not in placed_by_id}
        for lid, placed in placed_by_id.items():
            changes = _bounds_changes(source_lines.get(lid), placed)
            if changes:
                bounds[lid] = changes
        result["out_of_bounds"] = bounds
        if not bounds:
            del result["out_of_bounds"]
    return result
