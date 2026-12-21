# SPDX-License-Identifier: MIT
"""Rebuilds a built course's surroundings, its backdrop and ocean (course_surroundings.py), and saves the map.

build_course.py builds them with the rest of a course. Run this after preparing the site again
(prepare_course_site.py) or after the backdrop or ocean code changes, without rebuilding the course: the ground
squares, turf and water bodies are kept. Once the map is saved, every earlier Backdrop_<GUID> folder nothing
references any more is deleted (generated_folders.py); one still loaded in the session is kept and named in the report,
for `generated_folders.py --course` to remove later.

Run it headless with the editor closed (the map is otherwise open and locked):

    UnrealEditor-Cmd.exe <UOpenGolf.uproject> -unattended -nosplash -nopause -nosound -RenderOffscreen
        -DisablePlugins=ModelContextProtocol
        "-ExecCmds=\"py <this file> --source Saved/CourseDesign/CampestreSanJose --root /CampestreSanJose/Course,QUIT_EDITOR\""

It writes what it did to Saved/BuildCourseBackdrop.txt.
"""
import argparse
import json
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
REPORT = PROJECT / "Saved/BuildCourseBackdrop.txt"
sys.path.insert(0, str(HERE))
import asset_naming as names  # noqa: E402
import build_course  # noqa: E402
import course_surroundings  # noqa: E402
import generated_folders  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402


def rebuild(source, root, lines):
    layout = build_course.load_layout(source)
    recipe = json.loads((source / "recipe.json").read_text(encoding="utf-8"))
    if not (recipe.get("backdrop") or recipe.get("ocean")):
        lines.append("The site recipe has no backdrop or ocean block; nothing to do.")
        return True
    map_path = f"{root}/{names.course_map(build_course.course_name(layout))}"
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if not level.load_level(map_path):
        raise RuntimeError(f"Could not open {map_path}")
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    areas = [a for a in actors.get_all_level_actors() if isinstance(a, ue.OpenGolfTerrainArea)]
    if len(areas) != 1:
        raise RuntimeError(f"{map_path} has {len(areas)} terrain areas; expected one")
    low, high = course_surroundings.tile_range([unreal_xy(p) for p in layout["boundary_m"]])
    built = course_surroundings.build(areas[0], source, recipe, low, high, names.generated_backdrop(root))
    backdrop = [a for a in actors.get_all_level_actors() if a.actor_has_tag("OpenGolf.Terrain.Backdrop")]
    lines.append(f"Built {', '.join(built)} for squares {low} to {high}: {len(backdrop)} backdrop actors.")
    if not level.save_current_level():
        raise RuntimeError(f"Could not save {map_path}")
    lines.append(f"Saved {map_path}.")
    # The earlier backdrops' meshes were loaded with the map; let them go before asking what still uses them.
    ue.SystemLibrary.collect_garbage()
    removed, kept = generated_folders.remove_unreferenced(ue.EditorAssetLibrary, [names.generated_backdrop(root)],
                                                          prefixes=generated_folders.COURSE_PREFIXES, log=lines.append)
    lines.append(f"Earlier backdrops: {len(removed)} removed, {len(kept)} kept.")
    return True


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--source", required=True, help="The prepared site folder, such as Saved/CourseDesign/CampestreSanJose")
    parser.add_argument("--root", required=True, help="The course's content folder, such as /CampestreSanJose/Course")
    arguments = parser.parse_args()
    lines = []
    try:
        source = Path(arguments.source)
        ok = rebuild(source if source.is_absolute() else PROJECT / source, arguments.root, lines)
    except Exception as error:  # The report is the only output a headless run leaves.
        lines.append(f"Failed: {error!r}")
        ok = False
    lines.append("COMPLETE" if ok else "FAILED")
    REPORT.write_text("\n".join(lines) + "\n", encoding="utf-8")


if __name__ == "__main__":
    main()
