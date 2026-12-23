# SPDX-License-Identifier: MIT
"""Check a course's data before anything is built from it.

prepare_course_site.py checks the site recipe and the author's map edits before it downloads or writes anything, and
build_course.py checks the prepared layout and the assets the build needs before it creates the level: a build that
fails later leaves files that make the next one refuse the folder.

Each *_problems function returns (errors, warnings), and require_valid raises on any error and logs the warnings. A
warning is a value that may be right but is worth a look at the club's scorecard; nothing is corrected here.
Pure Python, so it runs in Unreal and is tested without it:

    python course_validate.py Assets/Data/CourseDesign/HunterRanch.json
"""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET

import apply_osm_changes
from course_bounds import contains

# Every course's tee sets, from the tips forward (Docs/CourseDesign/map_building_standard.md, rule 11).
TEE_SETS = ("Black", "Blue", "White", "Red")
RANGE_TEE = "range_tee"  # The practice range's tee is no set's (practice_range.PARTS).
BUNKER_TYPES = ("fairway_bunker", "greenside_bunker")
LARGE_STEP_YARDS = 90  # From one tee set to the next on one hole.


def hole_numbers(recipe):
    """The scorecard numbers of the holes the recipe lists, in the order of its par and tee_yards."""
    return list(recipe.get("source_holes") or range(1, recipe["hole_count"] + 1))


def recipe_problems(recipe):
    """The scorecard in a site recipe: par and the four tee sets, with a yardage for every hole."""
    numbers, sets = hole_numbers(recipe), recipe.get("tee_yards") or {}
    errors, warnings = [], []
    if len(recipe.get("par") or []) != len(numbers):
        errors.append(f"par lists {len(recipe.get('par') or [])} holes, not {len(numbers)}")
    if missing := [name for name in TEE_SETS if name not in sets]:
        errors.append(f"tee_yards lacks {', '.join(missing)}: every course has {', '.join(TEE_SETS)}")
    if extra := [name for name in sets if name not in TEE_SETS]:
        errors.append(f"tee_yards has {', '.join(extra)}: name the sets by rank and leave out extra card sets")
    if not missing and not extra and tuple(sets) != TEE_SETS:
        errors.append(f"tee_yards must list its sets in the order {', '.join(TEE_SETS)}")
    short = {name for name, yards in sets.items() if len(yards) != len(numbers)}
    errors += [f"tee_yards {name} lists {len(sets[name])} holes, not {len(numbers)}" for name in sets if name in short]
    ranked = [name for name in TEE_SETS if name in sets and name not in short]
    for slot, number in enumerate(numbers):
        for longer, shorter in zip(ranked, ranked[1:]):
            step = sets[longer][slot] - sets[shorter][slot]
            both = f"Hole {number}: {longer} is {sets[longer][slot]} yd and {shorter} {sets[shorter][slot]} yd"
            if step < 0:
                errors.append(f"{both}, so the longer set is the shorter one")
            elif step == 0:
                warnings.append(f"{both}: the same length")
            elif step >= LARGE_STEP_YARDS:
                warnings.append(f"{both}: {step} yd apart")
    return errors, warnings


def _edited(paths):
    """{(element, ID): (where it is, tags, element)} of the ways and relations the change files leave, in their order."""
    left = {}
    for number, path in enumerate(paths):
        for action in ET.parse(path).getroot():
            for element in action:
                if element.tag == "node":
                    continue
                own = element.get("id")
                key = element.tag, apply_osm_changes.moved(own, number * apply_osm_changes.RENUMBER)
                left.pop(key, None)
                if action.tag != "delete":
                    members = [apply_osm_changes.moved(m.get("ref"), number * apply_osm_changes.RENUMBER)
                               for m in element.findall("member") if m.get("type") == "way" and m.get("role") == "outer"]
                    tags = {t.get("k"): t.get("v") for t in element.findall("tag")}
                    left[key] = f"{Path(path).name} {element.tag}/{own}", tags, members
    return left


def edit_problems(paths):
    """The mapping conventions (AGENTS.md) on the author's iD edits, a recipe's .osc files in the order they apply."""
    left, errors = _edited(paths), []
    for where, tags, outer in left.values():
        if tags.get("golf") == "bunker":
            if tags.get("surface") != "sand" or tags.get("bunker_type") not in BUNKER_TYPES:
                errors.append(f"{where}: a bunker needs surface=sand and bunker_type={'|'.join(BUNKER_TYPES)}, "
                              f"not surface={tags.get('surface')} bunker_type={tags.get('bunker_type')}")
        elif tags.get("golf") == "tee":
            names = [part.strip().lower() for part in tags.get("tee", "").split(";")]
            if names != [RANGE_TEE] and not all(name in map(str.lower, TEE_SETS) for name in names):
                errors.append(f"{where}: a tee box needs tee={'|'.join(TEE_SETS).lower()}, not tee={tags.get('tee')}")
        elif tags.get("golf") == "fairway" and tags.get("type") == "multipolygon":
            for ref in outer:
                way = left.get(("way", ref))
                if way and way[1].get("golf") == "fairway":
                    errors.append(f"{way[0]}: a multipolygon fairway keeps its tags on the relation, not on its outer way")
    return errors, []


def map_problems(collection):
    """Islands in the mapped fairways that nothing is mapped in. A surface is drawn whole, with what lies in it over it,
    so such an island would be fairway."""
    shapes = [f for f in collection["features"] if f["geometry"]["type"] == "Polygon"]
    # The mean of a small closed ring's points: inside it unless it is a deep crescent, which an island is not.
    middles = [(f["id"], [sum(axis) / len(axis) for axis in zip(*f["geometry"]["coordinates"][0][:-1])])
               for f in shapes if f["properties"]["kind"] != "course_boundary"]
    warnings = []
    for fairway in (f for f in shapes if f["properties"]["kind"] == "fairway"):
        for ring in fairway["geometry"]["coordinates"][1:]:
            if not any(fid != fairway["id"] and contains(ring[:-1], middle) for fid, middle in middles):
                x, y = ring[0]
                warnings.append(f"{fairway['id']} has an island at {y:.6f}, {x:.6f} that nothing is mapped in: "
                                "it is drawn as fairway")
    return [], warnings


def build_problems(layout, assets, missing_files, exists):
    """What build_course.py needs: a tee for every published set, its assets (exists(path) says whether one is there)
    and the baked turf field, of which missing_files are not there."""
    errors = []
    for hole in layout["holes"]:
        if missing := [name for name in hole.get("published_yards", {}) if name not in hole.get("tees_m", {})]:
            errors.append(f"Hole {hole['number']} has no {', '.join(missing)} tee: prepare the course again")
    if gone := sorted({path for path in assets if not exists(path)}):
        errors.append(f"Missing assets: {', '.join(gone)}")
    if missing_files:
        errors.append(f"The turf field is not baked (course_turf.py bake <Course>): {', '.join(missing_files)}")
    return errors, []


def destination_problems(assets, root, tiles):
    """Problems with building into root, which holds assets (object paths): it must be empty apart from its ground
    squares under tiles (Generated/Tiles), which the build reuses where their content has not changed."""
    other = [str(path) for path in assets if not str(path).startswith(tiles + "/")]
    if not other:
        return []
    return [f"Choose an empty destination to preserve existing course edits: {root} holds {len(other)} assets besides "
            f"its ground squares, such as {other[0]}."]


def require_valid(*results, log=print):
    """Logs every warning in results, (errors, warnings) pairs, and raises one ValueError with all their errors."""
    for _, warnings in results:
        for warning in warnings:
            log(f"COURSE_CHECK {warning}")
    if errors := [error for found, _ in results for error in found]:
        raise ValueError("Fix the course data first:\n- " + "\n- ".join(errors))


if __name__ == "__main__":
    from prepare_course_site import edit_files, load_recipe
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("site", type=Path, nargs="+", help="Site recipes, Assets/Data/CourseDesign/<Course>.json")
    for site in parser.parse_args().site:
        print(site.stem)
        config = load_recipe(site.resolve())
        require_valid(recipe_problems(config), edit_problems(edit_files(site.resolve(), config)))
