# SPDX-License-Identifier: MIT
"""One-off for a course built before water bodies, such as Hunter Ranch: each lake, drawn as an SM_Lake_NN mesh,
becomes an AOpenGolfWaterBody labelled Water_Lake01, Water_Lake02, ... in the Outliner folder Water. The outlines are
the surveyed ones the course was built from, in its committed layout (Assets/Data/CourseDesign/<Course>/
source_layout.json; corrections never move lakes). Each body follows its lake point for point, fits its level just
under the lowest bank and carves its bed into the terrain (UOpenGolfTerrainBuilder::SyncWaterBeds). The ground squares
the beds reach are rebuilt, the SM_Lake actors are removed, and the map and terrain are saved. Run it again with --saved, in a fresh editor, to delete the generated folders nothing uses any more: the lake
meshes and the squares' earlier builds (a folder loaded in the session that replaced it is kept).

Run it headless with the editor closed (the map is otherwise open and locked):

    UnrealEditor-Cmd.exe <UOpenGolf.uproject> -unattended -nosplash -nopause -nosound -RenderOffscreen
        -DisablePlugins=ModelContextProtocol "-ExecCmds=\"py <this file> --map /HunterRanch/Course/L_HunterRanch,QUIT_EDITOR\""

It writes what it did to Saved/MigrateCourseWater.txt. Run again on a migrated map, it fits the levels, carves the beds
and rebuilds their squares once more.
"""
import argparse
import json
import math
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
import asset_naming as names  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402
import course_water  # noqa: E402
import generated_folders  # noqa: E402
import layout_snapshot  # noqa: E402

REPORT = PROJECT / 'Saved/MigrateCourseWater.txt'
# OpenGolfTerrainTiles::TileM: an imported course's ground is built in squares of this size, in terrain-local metres.
TILE_M = 64.0
# Rebuild a square that comes this close to a bed, so the squares either side of its edge agree.
TILE_REACH_M = 2.0
# The lake meshes courses were built with: SM_Lake_01.
LAKE_MESH = 'SM_Lake_'


def editor_actors():
    return ue.get_editor_subsystem(ue.EditorActorSubsystem)


def surveyed_lakes(map_path):
    """The lake outlines of the course whose map is map_path (L_<Course>), in world cm, from its committed layout."""
    course = map_path.rsplit('/', 1)[1].removeprefix('L_')
    layout = layout_snapshot.site_folder(course) / layout_snapshot.FILES[0]
    if not layout.is_file():
        raise RuntimeError(f'No committed layout for {course} at {layout}')
    return [[ue.Vector2D(*unreal_xy(p, 100)) for p in lake['outline_m']]
            for lake in json.loads(layout.read_text(encoding='utf-8')).get('water', [])]


def lake_actors():
    """The SM_Lake_NN actors the course builder placed."""
    found = []
    for actor in editor_actors().get_all_level_actors():
        if isinstance(actor, ue.StaticMeshActor):
            mesh = actor.static_mesh_component.static_mesh
            if mesh and mesh.get_name().startswith(LAKE_MESH):
                found.append(actor)
    return found


def squares(beds):
    """The ground squares, as (col, row), that the beds' outlines reach, in terrain-local metres."""
    found = set()
    for bed in beds:
        xs = [p.x for p in bed.outline_m]
        ys = [p.y for p in bed.outline_m]
        for col in range(math.floor((min(xs) - TILE_REACH_M) / TILE_M), math.floor((max(xs) + TILE_REACH_M) / TILE_M) + 1):
            for row in range(math.floor((min(ys) - TILE_REACH_M) / TILE_M), math.floor((max(ys) + TILE_REACH_M) / TILE_M) + 1):
                found.add((col, row))
    return sorted(found)


def migrate(map_path, lines):
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if not level.load_level(map_path):
        raise RuntimeError(f'Could not open {map_path}')
    ue.EditorLoadingAndSavingUtils.fully_load_assets([ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()])
    root = map_path.rsplit('/', 1)[0]
    areas = [a for a in editor_actors().get_all_level_actors() if isinstance(a, ue.OpenGolfTerrainArea)]
    if len(areas) != 1:
        raise RuntimeError(f'Expected one terrain area in {map_path}, found {len(areas)}')
    area = areas[0]

    bodies = [a for a in editor_actors().get_all_level_actors() if isinstance(a, ue.OpenGolfWaterBody)]
    if not bodies:
        for index, outline in enumerate(surveyed_lakes(map_path), start=1):
            bodies.append(course_water.lake_body(outline, index))
            lines.append(f'{bodies[-1].get_actor_label()}: {len(outline)} outline points.')
        if not bodies:
            lines.append(f'{map_path} has no lakes; nothing to do.')
            return True
    for actor in lake_actors():
        lines.append(f'Removed {actor.get_actor_label()}.')
        editor_actors().destroy_actor(actor)

    for body in bodies:
        body.fit_level_to_banks()
        lines.append(f'{body.get_actor_label()}: level {body.get_level_cm():.1f} cm, '
                     f'area {abs(signed_area(body.get_outline_cm())) / 1e4:.0f} m^2.')
    if not ue.OpenGolfTerrainBuilder.sync_water_beds(area):
        lines.append('The water beds were already carved.')
    beds = list(area.definition.get_editor_property('water_beds'))
    lines.append(f'{len(beds)} water beds carved.')

    tiles = squares(beds)
    with ue.ScopedSlowTask(len(tiles), 'Carving the lake beds into the ground') as task:
        for col, row in tiles:
            task.enter_progress_frame(1)
            # A bool function with an out parameter gives None when it fails, and otherwise its (empty) error.
            if ue.OpenGolfTerrainBuilder.build_course_tile(area, ue.IntPoint(col, row), names.generated_tiles(root)) is None:
                raise RuntimeError(f'Could not rebuild the ground square {col},{row}')
    lines.append(f'{len(tiles)} ground squares rebuilt: {", ".join(f"{c},{r}" for c, r in tiles)}.')

    if not ue.EditorAssetLibrary.save_loaded_asset(area.definition, False):
        raise RuntimeError('Could not save the terrain definition')
    if not level.save_current_level():
        raise RuntimeError(f'Could not save {map_path}')
    lines.append(f'Saved {map_path} and {area.definition.get_name()}. Run again with --saved to delete the generated '
                 'folders it no longer uses.')
    return True


def remove_unused(map_path, lines):
    root = map_path.rsplit('/', 1)[0]
    removed, kept = generated_folders.remove_unreferenced(
        ue.EditorAssetLibrary, [names.generated_tiles(root), names.generated_water(root)],
        prefixes=generated_folders.COURSE_PREFIXES, log=lines.append)
    lines.append(f'{len(removed)} unused generated folders deleted, {len(kept)} kept.')
    return True


def signed_area(points):
    return sum(a.x * b.y - b.x * a.y for a, b in zip(points, points[1:] + points[:1])) / 2


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--map', required=True, help='The course map, such as /HunterRanch/Course/L_HunterRanch')
    parser.add_argument('--saved', action='store_true', help='Only delete the generated folders the saved map no longer uses')
    arguments = parser.parse_args()
    lines = []
    try:
        ok = (remove_unused if arguments.saved else migrate)(arguments.map, lines)
    except Exception as error:  # The report is the only output a headless run leaves.
        lines.append(f'Failed: {error!r}')
        ok = False
    lines.append('COMPLETE' if ok else 'FAILED')
    REPORT.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    for line in lines:
        ue.log(line)


main()
