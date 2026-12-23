# SPDX-License-Identifier: MIT
"""Give a course built in squares (first: Hunter Ranch) Training's water, without touching Training's assets.

Training's pond (ApplyTrainingShore.py) is a maintained course pond: murky olive water (MI_TrainingPond), a natural
bank (training_shore.NATURAL_BANK: the turf rolls over a short lip to a bare face 16 cm over the water, 1.95 m deep)
and wet, stained soil at the waterline (the rough ground's shore field). This gives each of the course's water bodies
the same:

1. lays each body on its lake as corrected (course_water.corrected_lakes: the committed layout and the author's lake
   corrections, water_trace.py);
2. sets its water to MI_TrainingPond and its bank to the natural bank, and fits its level to the banks;
3. carves the beds (UOpenGolfTerrainBuilder::SyncWaterBeds, which refills the water and refits the plugin's lakes) and
   rebuilds every ground square the old or new beds reach, with the bank's fine ground (OpenGolfWaterBanks); a bank
   taller than its face is graded down to it at 1 in 2 (FOpenGolfWaterBed::GradeReachM), and the report lists any
   play surface or placed tree the slope lowers;
4. bakes the course's own shore field into /<Course>/Turf/Textures (training_shore.configure_course) for its rough;
5. saves the terrain definition and the map, then gives the course its blades again as its recipe says
   (ApplyCourseTurf.py --blades): baked ones, which a square rebuild leaves out, are baked again; a course whose
   blades are placed while playing needs no bake.

Run it headless with the editor closed (the map is otherwise open and locked):

    UnrealEditor-Cmd.exe <UOpenGolf.uproject> -unattended -nosplash -nopause -nosound -RenderOffscreen
        -DisablePlugins=ModelContextProtocol "-ExecCmds=\\"py <this file> --course HunterRanch,QUIT_EDITOR\\""

It writes what it did to Saved/ApplyCourseWater.txt. Then, in a fresh editor, MigrateCourseWater.py --saved --map
<map> deletes the generated folders the map no longer uses. Run again, it does it all once more.
"""
import argparse
import math
from pathlib import Path
import sys
import traceback

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import ApplyCourseTurf as course_turf_apply  # noqa: E402
import asset_naming as names  # noqa: E402
import course_turf as turf  # noqa: E402
import course_water  # noqa: E402
import savanna_assets as s  # noqa: E402
import training_shore as shore  # noqa: E402

REPORT = PROJECT / 'Saved/ApplyCourseWater.txt'
OWNER = 'OpenGolfSavanna.ApplyCourseWater.v1'


def actors():
    return ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()


def signed_area(points):
    return sum(a.x * b.y - b.x * a.y for a, b in zip(points, points[1:] + points[:1])) / 2


def inside(outline, x, y):
    found = False
    for a, b in zip(outline, outline[1:] + outline[:1]):
        if (a.y > y) != (b.y > y) and x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x:
            found = not found
    return found


def trees_in_water(bodies):
    """Placed trees (BP_Tree_*) whose trunk now stands inside a body's outline: they must be moved by hand."""
    found = []
    for actor in actors():
        if not str(actor.get_class().get_name()).startswith('BP_Tree_'):
            continue
        where = actor.get_actor_location()
        for body in bodies:
            if inside(list(body.get_outline_cm()), where.x, where.y):
                found.append(f'{actor.get_actor_label()} ({where.x / 100:.1f}, {where.y / 100:.1f}) m in {body.get_actor_label()}')
    return found


def lowered_ground(area, beds, step=0.5, limit_m=0.01):
    """Where the beds lower the ground outside the water (a graded bank's slope, FOpenGolfWaterBed::GradeReachM): the
    regions other than rough that it lowers by more than limit_m, with how far (m), and the placed trees standing on
    ground it lowers by more than 5 cm, which then float. Sampled every step over each bed's box out to its reach, on
    ground left over 10 cm above the water."""
    definition = area.definition
    points = []
    for bed in beds:
        x0, y0, x1, y1 = course_water.bed_box(bed)
        for row in range(int((y1 - y0) / step) + 1):
            for col in range(int((x1 - x0) / step) + 1):
                points.append(ue.Vector2D(x0 + col * step, y0 + row * step))
    before = definition.heights_at(points, True)
    after = definition.heights_at(points, False)
    # Outside the water a bank stands over it; inside, the ground is under it but for the face's last few centimetres.
    over = max(bed.level_m for bed in beds) + 0.1
    lowered = [(p, b - a) for p, b, a in zip(points, before, after) if b - a > limit_m and a > over]
    regions = {}
    for region in definition.get_editor_property('regions'):
        kind = region.surface.get_editor_property('surface') if region.surface else None
        surface = str(getattr(kind, 'name', kind)).lower()
        if surface == 'rough' or len(region.outline_m) < 3:
            continue
        name = f'{region.name} ({surface})'
        outline = list(region.outline_m)
        xs, ys = [p.x for p in outline], [p.y for p in outline]
        for p, depth in lowered:
            if min(xs) <= p.x <= max(xs) and min(ys) <= p.y <= max(ys) and inside(outline, p.x, p.y):
                regions[name] = max(regions.get(name, 0.0), depth)
    transform = area.get_actor_transform()
    trees, where = [], []
    for actor in actors():
        if str(actor.get_class().get_name()).startswith('BP_Tree_'):
            local = transform.inverse_transform_location(actor.get_actor_location())
            trees.append(actor)
            where.append(ue.Vector2D(local.x / 100, local.y / 100))
    floating = []
    if trees:
        for actor, b, a in zip(trees, definition.heights_at(where, True), definition.heights_at(where, False)):
            if b - a > 0.05:
                floating.append(f'{actor.get_actor_label()} ({b - a:.2f} m)')
    return regions, floating


def apply(course, lines):
    map_path = turf.COURSES[course]['map']
    root = map_path.rsplit('/', 1)[0]
    level = ue.get_editor_subsystem(ue.LevelEditorSubsystem)
    if not level.load_level(map_path):
        raise RuntimeError(f'Could not open {map_path}')
    ue.EditorLoadingAndSavingUtils.fully_load_assets([ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()])
    areas = [a for a in actors() if isinstance(a, ue.OpenGolfTerrainArea)]
    if len(areas) != 1:
        raise RuntimeError(f'Expected one terrain area in {map_path}, found {len(areas)}')
    area = areas[0]
    water = s.required(shore.POND_PATH)

    before = [course_water.bed_box(bed) for bed in area.definition.get_editor_property('water_beds')]
    lakes = course_water.corrected_lakes(map_path)
    numbered = {names.water_body(names.lake(index)): outline for index, outline in enumerate(lakes, start=1)}
    bodies = [a for a in actors() if isinstance(a, ue.OpenGolfWaterBody)]
    if not bodies:
        lines.append(f'{map_path} has no water bodies: run MigrateCourseWater.py first.')
        return False
    for body in bodies:
        label = str(body.get_actor_label())
        old_level, old_area = body.get_level_cm(), abs(signed_area(list(body.get_outline_cm()))) / 1e4
        if label in numbered:
            course_water.set_outline(body, numbered[label])
        body.modify()
        body.set_editor_property('water_material', water)
        shore.apply_natural_bank(body)
        lines.append(f'{label}: {shore.POND_NAME}, natural bank; level {old_level:.1f} -> {body.get_level_cm():.1f} cm, '
                     f'area {old_area:.0f} -> {abs(signed_area(list(body.get_outline_cm()))) / 1e4:.0f} m^2'
                     + ('' if label in numbered else ' (no lake in the layout for it: outline kept)') + '.')

    ue.OpenGolfTerrainBuilder.sync_water_beds(area)
    beds = list(area.definition.get_editor_property('water_beds'))
    tiles = course_water.squares(before + [course_water.bed_box(bed) for bed in beds])
    course_water.rebuild_squares(area, root, tiles)
    lines.append(f'{len(beds)} water bed(s) carved; {len(tiles)} ground squares rebuilt: {", ".join(f"{c},{r}" for c, r in tiles)}.')
    for index, bed in enumerate(beds):
        lines.append(f'Bed {index}: banks taller than the face graded up to {bed.grade_reach_m:.2f} m out.')
    regions, floating = lowered_ground(area, beds)
    lines.append('Regions the graded banks lower by over 1 cm: '
                 + ('; '.join(f'{name} ({depth:.2f} m)' for name, depth in sorted(regions.items())) if regions else 'none') + '.')
    lines.append('Trees on ground lowered by over 5 cm (lower them by hand): ' + ('; '.join(floating) if floating else 'none') + '.')
    for body in bodies:
        lines.append(f'{body.get_actor_label()}: drawn by {len(body.get_editor_property("lakes"))} plugin lake(s), '
                     f'level {body.get_level_cm():.1f} cm.')

    rough = s.required(f'{turf.mount(course)}/{turf.FOLDER}/Materials/{turf.ground_name(course, "rough")}')
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER):
        bounds = shore.configure_course(rough, area.definition, course)
    lines.append(f'Shore field {shore.course_field_name(course)} over {bounds[2]:.1f} x {bounds[3]:.1f} m on {rough.get_name()}.'
                 if bounds else f'No water has a shore: {rough.get_name()} points at no shore.')

    if not ue.EditorAssetLibrary.save_loaded_asset(area.definition, False):
        raise RuntimeError('Could not save the terrain definition')
    if not level.save_current_level():
        raise RuntimeError(f'Could not save {map_path}')
    lines.append(f'Saved {map_path} and {area.definition.get_name()}.')

    lines.append(course_turf_apply.place_blades(course))
    standing = trees_in_water(bodies)
    lines.append('Trees now standing in water (move them by hand): ' + ('; '.join(standing) if standing else 'none') + '.')
    lines.append(f'Run MigrateCourseWater.py --saved --map {map_path} in a fresh editor to delete the unused generated folders.')
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--course', required=True, choices=sorted(turf.COURSES))
    arguments = parser.parse_args()
    lines = []
    try:
        ok = apply(arguments.course, lines)
    except Exception as error:  # The report is the only output a headless run leaves.
        lines.append(f'Failed: {error!r}')
        lines.append(traceback.format_exc())
        ok = False
    lines.append('COMPLETE' if ok else 'FAILED')
    REPORT.write_text('\n'.join(lines) + '\n', encoding='utf-8')
    for line in lines:
        ue.log(line)


main()
