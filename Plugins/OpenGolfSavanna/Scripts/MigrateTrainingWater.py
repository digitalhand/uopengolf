# SPDX-License-Identifier: MIT
"""One-off: turns Training's hand-drawn pond spline (S_Water, a plain actor holding a closed spline) into a water body,
AOpenGolfWaterBody labelled Water_TrainingPond in the Outliner folder Water. The new body keeps every spline point,
tangent and point type in plan, fits its level just under the lowest bank, and replaces S_Water. The map is saved.

Run it headless with the editor closed (the map is otherwise open and locked):

    UnrealEditor-Cmd.exe <UOpenGolf.uproject> -unattended -nosplash -nopause -nosound -RenderOffscreen
        -DisablePlugins=ModelContextProtocol "-ExecCmds=\"py <this file>,QUIT_EDITOR\""

It writes what it did to Saved/MigrateTrainingWater.txt. Run again, it fits the pond's level to the banks once more.
"""
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import asset_naming as names

MAP = '/Game/UOpenGolf/Maps/L_SavannaRange'
SOURCE = 'S_Water'
LABEL = names.water_body('TrainingPond')
REPORT = PROJECT / 'Saved/MigrateTrainingWater.txt'
WORLD = ue.SplineCoordinateSpace.WORLD


def actors():
    return ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()


def spline_of(actor):
    splines = actor.get_components_by_class(ue.SplineComponent)
    return splines[0] if splines else None


def migrate(lines):
    ue.get_editor_subsystem(ue.LevelEditorSubsystem).load_level(MAP)
    body = next((a for a in actors() if a.get_actor_label() == LABEL), None)
    if body:
        lines.append(f'{LABEL} is already in the map; fitting its level again.')
        return fit_and_save(body, lines)
    source = next((a for a in actors() if a.get_actor_label() == SOURCE), None)
    spline = spline_of(source) if source else None
    if not spline or spline.get_number_of_spline_points() < 3:
        lines.append(f'No {SOURCE} with a spline of three or more points in {MAP}.')
        return False
    count = spline.get_number_of_spline_points()
    points = [spline.get_location_at_spline_point(i, WORLD) for i in range(count)]
    arrives = [spline.get_arrive_tangent_at_spline_point(i, WORLD) for i in range(count)]
    leaves = [spline.get_leave_tangent_at_spline_point(i, WORLD) for i in range(count)]
    types = [spline.get_spline_point_type(i) for i in range(count)]
    lines.append(f'{SOURCE}: {count} points, closed loop {spline.is_closed_loop()}.')

    # Placed at the outline's middle, at its lowest point for now: fitting moves it to the banks.
    middle = ue.Vector(sum(p.x for p in points) / count, sum(p.y for p in points) / count, min(p.z for p in points))
    body = ue.get_editor_subsystem(ue.EditorActorSubsystem).spawn_actor_from_class(ue.OpenGolfWaterBody, middle)
    body.set_actor_label(LABEL)
    body.set_folder_path('Water')
    outline = body.outline
    outline.modify()
    outline.set_spline_points(points, WORLD, False)
    for i in range(count):
        outline.set_spline_point_type(i, types[i], False)
        flat_arrive = ue.Vector(arrives[i].x, arrives[i].y, 0)
        flat_leave = ue.Vector(leaves[i].x, leaves[i].y, 0)
        outline.set_tangents_at_spline_point(i, flat_arrive, flat_leave, WORLD, False)
    outline.set_closed_loop(True, False)
    outline.update_spline()
    ue.get_editor_subsystem(ue.EditorActorSubsystem).destroy_actor(source)
    lines.append(f'Removed {SOURCE}.')
    return fit_and_save(body, lines)


def fit_and_save(body, lines):
    before = body.get_level_cm()
    body.fit_level_to_banks()
    plan = body.get_outline_cm()
    lines.append(f'{LABEL}: level {before:.1f} -> {body.get_level_cm():.1f} cm, {len(plan)} outline samples, '
                 f'area {abs(signed_area(plan)) / 1e4:.0f} m^2.')
    if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
        lines.append(f'Could not save {MAP}.')
        return False
    lines.append(f'Saved {MAP}.')
    return True


def signed_area(points):
    return sum(a.x * b.y - b.x * a.y for a, b in zip(points, points[1:] + points[:1])) / 2


def main():
    lines = []
    try:
        ok = migrate(lines)
    except Exception as error:  # The report is the only output a headless run leaves.
        lines.append(f'Failed: {error!r}')
        ok = False
    lines.append('COMPLETE' if ok else 'FAILED')
    REPORT.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    for line in lines:
        ue.log(line)


main()
