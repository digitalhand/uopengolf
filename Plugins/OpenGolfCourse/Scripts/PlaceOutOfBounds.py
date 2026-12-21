# SPDX-License-Identifier: MIT
"""Place a built course's out-of-bounds lines in its map, or bring them up to date, and save the map.

    py "<project>/Plugins/OpenGolfCourse/Scripts/PlaceOutOfBounds.py" --map /CampestreSanJose/Course/L_CampestreSanJose

The lines are the course's committed layout's (Assets/Data/CourseDesign/<Course>/source_layout.json "out_of_bounds",
from the site recipe through course_bounds.py) with the author's corrections (corrections.json "out_of_bounds"). Each
is an AOpenGolfOutOfBounds actor labelled OutOfBounds_<id> in the Rules/OutOfBounds folder: one already in the map is
reshaped, a missing one is placed. A line in the map that the layout does not have is left alone and named in the log,
so a line drawn by hand survives; SaveCourseCorrections.py keeps it. build_course.py places the lines of a new course
with bounds_actor.

Reshape a line by eye by moving its spline points (they stay on the ground); its stakes follow. Then run
SaveCourseCorrections.py so a rebuild keeps the change.
"""
import argparse
import json
from pathlib import Path
import sys

import unreal as ue

sys.path.insert(0, str(Path(__file__).resolve().parent))
import asset_naming as names  # noqa: E402
import course_corrections  # noqa: E402
from course_coordinates import source_xy, unreal_xy  # noqa: E402
import layout_snapshot  # noqa: E402

LABEL_PREFIX = names.out_of_bounds("") + "_"
SIDES = {"in": ue.OpenGolfBoundsSide.INSIDE_IN_BOUNDS, "out": ue.OpenGolfBoundsSide.INSIDE_OUT_OF_BOUNDS}


def bounds_actor(line, actor=None):
    """OutOfBounds_<id>: the out-of-bounds actor of one layout line (course_bounds.line), placed, or actor reshaped to
    it. Its points go on the terrain's ground, so the course's terrain area must already have its definition."""
    outline = [ue.Vector2D(*unreal_xy(p, 100)) for p in line["outline_m"]]
    if actor is None:
        count = len(outline)
        middle = ue.Vector(sum(p.x for p in outline) / count, sum(p.y for p in outline) / count, 0)
        actor = ue.get_editor_subsystem(ue.EditorActorSubsystem).spawn_actor_from_class(ue.OpenGolfOutOfBounds, middle)
        actor.set_actor_label(names.out_of_bounds(line["id"]))
        actor.set_folder_path(names.OUT_OF_BOUNDS_FOLDER)
    actor.modify()
    actor.set_editor_property("holes", list(line["holes"]))
    actor.set_editor_property("side", SIDES[line["side"]])
    actor.set_outline(outline)
    return actor


def corrected_bounds(map_path):
    """The out-of-bounds lines of the course whose map is map_path (L_<Course>): its committed layout's, with the
    author's corrections. Empty when the course has none; its boundary then judges out of bounds."""
    course = map_path.rsplit("/", 1)[1].removeprefix("L_")
    site = layout_snapshot.site_folder(course)
    layout = site / layout_snapshot.FILES[0]
    if not layout.is_file():
        raise RuntimeError(f"No committed layout for {course} at {layout}")
    fixes = site / "corrections.json"
    corrected = course_corrections.apply(json.loads(layout.read_text(encoding="utf-8")),
                                         json.loads(fixes.read_text(encoding="utf-8")) if fixes.is_file() else None)
    return corrected.get("out_of_bounds", [])


def level_lines():
    """The open level's out-of-bounds actors by line id, read from their labels (OutOfBounds_<id>; a line drawn by
    hand without that prefix is known by its whole label)."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    actors = ue.GameplayStatics.get_all_actors_of_class(world, ue.OpenGolfOutOfBounds)
    return {actor.get_actor_label().removeprefix(LABEL_PREFIX): actor for actor in actors}


def placed_bounds(east_south=True):
    """The open level's out-of-bounds lines as layout lines in local metres, for course_corrections.capture."""
    for line_id, actor in level_lines().items():
        outline = actor.get_editor_property("outline")
        points = [source_xy(outline.get_location_at_spline_point(i, ue.SplineCoordinateSpace.WORLD), 100, east_south)
                  for i in range(outline.get_number_of_spline_points())]
        side = "out" if actor.get_editor_property("side") == SIDES["out"] else "in"
        yield {"id": line_id, "holes": sorted(actor.get_editor_property("holes")), "side": side, "outline_m": points}


def place(map_path):
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if ue.EditorLoadingAndSavingUtils.get_dirty_map_packages():
        raise ValueError("Save your editor changes before placing out-of-bounds lines.")
    if not level.load_level(map_path):
        raise RuntimeError(f"Could not open {map_path}")
    lines = corrected_bounds(map_path)
    if not lines:
        raise ValueError(f"The course of {map_path} has no out-of-bounds lines: add \"out_of_bounds\" to its site recipe "
                         "(course_bounds.py) and prepare the site again, or add them under corrections.json \"out_of_bounds\".")
    placed = level_lines()
    for line in lines:
        bounds_actor(line, placed.get(line["id"]))
    extra = sorted(set(placed) - {line["id"] for line in lines})
    if not level.save_current_level():
        raise RuntimeError(f"Could not save {map_path}")
    ue.log(f"OUT_OF_BOUNDS_PLACED {map_path} lines={','.join(line['id'] for line in lines)}"
           + (f" not_in_layout={','.join(extra)}" if extra else ""))


def main(argv):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--map", required=True, help="The course map, such as /CampestreSanJose/Course/L_CampestreSanJose")
    place(parser.parse_args(argv).map)


if __name__ == "__main__":
    main(sys.argv[1:])
