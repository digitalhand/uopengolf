# SPDX-License-Identifier: MIT
"""A level's spline boundaries. Edit them in the open level and the turf follows (Docs/TurfBoundaries.md).

Boundary actors (AOpenGolfSurfaceBoundary, Outliner folder Terrain/Boundaries) draw the level's surfaces: any number of
fairways, greens, fairway bunkers, greenside bunkers and tee boxes, and the collars and first cuts. Move their points
and tangents, add or delete points, move, turn, scale, grow, shrink, duplicate or delete them. A regeneration:

1. samples every outline to within 2 mm of its spline;
2. redraws each collar and first cut that follows the map building standard (training_spline_layout.py) around its
   green or stretch of fairway; one edited by hand keeps its shape until its Reset To Standard button;
3. carves the water bodies' lake beds (Outliner folder Water) and adds first-cut rings to ponds with mown banks,
   then cuts the detailed ground into one mesh per kind exactly along the outlines, tagged by kind (fairway,
   first_cut, collar, green, teebox, bunker_fairway, bunker, rough), each with its turf material and physical surface
   (UOpenGolfTerrainBuilder::BuildBoundarySurfaces), and updates the terrain regions and turf textures, the soil at
   the water's edge among them (training_shore.py);
4. places the turf blades on their kinds' faces and folds every blade along its kind's edge.

Modes:

    py ".../TrainingSplines.py"          Full rebuild (the Rebuild Training Surfaces button): backs up the map and terrain
                                         definition (Saved/TerrainBackups), places and bakes all course grass, saves the
                                         map.
    py ".../TrainingSplines.py" --auto   What UOpenGolfBoundaryEditorSubsystem runs after each boundary edit: places the
                                         blades again only in the 64 m squares the edit reached, when it can, and leaves
                                         the map for you to save. Ground meshes, the terrain definition and textures are
                                         saved as it goes, so a map closed unsaved is regenerated on opening.
    py ".../TrainingSplines.py" --saved  After the map is saved: removes generated ground and grass folders nothing uses.
    py ".../TrainingSplines.py" --seed   Adds the drawn boundaries the map lacks, from the terrain regions and level tee.

All of them work on the level that is open, and write its ground and grass to Generated/TrainingSplines beside the map.
No shipped map has boundaries: courses are built from map data (build_course.py). The turf field, its materials and the
blade presets are the shared ones in /OpenGolfSavanna/CutTurf, so one level at a time can draw from them.
"""
from pathlib import Path
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import time

import unreal as ue

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ApplyCutTurf as turf
import training_shore
import training_turf as training
from training_spline_fit import fit_ring

KINDS = {'Fairway': ue.OpenGolfBoundaryKind.FAIRWAY, 'Green': ue.OpenGolfBoundaryKind.GREEN,
         'Bunker': ue.OpenGolfBoundaryKind.FAIRWAY_BUNKER, 'GreensideBunker': ue.OpenGolfBoundaryKind.BUNKER,
         'TeeBox': ue.OpenGolfBoundaryKind.TEE_BOX, 'Collar': ue.OpenGolfBoundaryKind.COLLAR,
         'FirstCut': ue.OpenGolfBoundaryKind.FIRST_CUT}
DRAWN = ('Fairway', 'Green', 'Bunker', 'GreensideBunker', 'TeeBox')
# Each needs at least one boundary (training_spline_layout.REQUIRED).
REQUIRED = ('Fairway', 'Green', 'Bunker', 'GreensideBunker')
DERIVED = ('Collar', 'FirstCut')
LABELS = {'Bunker': 'FairwayBunker'}
FOLDER = 'Terrain/Boundaries'
# Each face kind's ground: a region's surface preset, the first cut's own preset, or the terrain's default (rough). A
# tee box plays and looks as fairway.
KIND_REGIONS = {'fairway': 'Fairway', 'teebox': 'Fairway', 'green': 'Green', 'collar': 'Fringe', 'bunker_fairway': 'Bunker',
                'bunker': 'GreensideBunker'}
PRESETS = '/OpenGolfSavanna/CutTurf/Presets/'
MATERIALS = '/OpenGolfSavanna/CutTurf/Materials/'
FIRST_CUT_SURFACE = PRESETS + 'DA_TurfFirstCut'
WORLD = ue.SplineCoordinateSpace.WORLD
# ConvertSplineToPolyLine's tolerance is a squared distance in centimetres: 0.04 keeps every point within 2 mm.
SAMPLE_TOLERANCE_CM2 = 0.04
PENDING_GRASS_TAG = 'OpenGolf.Terrain.PendingCourseGrass'


def generated():
    """The open level's folder for generated ground and grass."""
    return turf.generated_folder(turf.open_map()) + '/TrainingSplines'


def check_turf_assets():
    """The Training presets and blade instances a regeneration places, made by ApplyTrainingTurf.py."""
    library = ue.EditorAssetLibrary
    missing = [name for name in training.SAMPLE_PRESETS if not library.does_asset_exist(PRESETS + name)]
    missing += [name for name in training.EDGE_INSTANCES.values() if not library.does_asset_exist(MATERIALS + name)]
    if missing:
        raise RuntimeError(f'Training turf assets are missing ({", ".join(missing)}): run ApplyTrainingTurf.py --materials, '
                           'then --presets, then Rebuild Training Surfaces (Docs/TurfBoundaries.md)')


def editor_world():
    return ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()


def subsystem():
    """The editor subsystem that runs regenerations, told when one starts and ends; None without the plugin."""
    try:
        return ue.get_editor_subsystem(ue.OpenGolfBoundaryEditorSubsystem)
    except Exception:
        return None


def boundaries():
    return [a for a in ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
            if isinstance(a, ue.OpenGolfSurfaceBoundary)]


def label(name, index=0):
    return 'Boundary_' + LABELS.get(name, name) + (str(index + 1) if index else '')


def spawn(area, name, index=0):
    actor = ue.get_editor_subsystem(ue.EditorActorSubsystem).spawn_actor_from_class(
        ue.OpenGolfSurfaceBoundary, area.get_actor_location())
    actor.set_editor_property('surface_kind', KINDS[name])
    actor.set_actor_label(label(name, index))
    actor.set_folder_path(FOLDER)
    return actor


def write_ring(area, actor, handles):
    """Points and tangents of a closed spline from (position, arrive, leave) handles in terrain metres."""
    actor.modify()
    actor.outline.modify()
    actor.seed_outline(area, [ue.Vector2D(*p) for p, _, _ in handles])
    transform = area.get_actor_transform()
    origin = area.get_actor_location()
    for i, (_, arrive, leave) in enumerate(handles):
        actor.outline.set_tangents_at_spline_point(
            i, transform.transform_location(ue.Vector(*arrive, 0) * 100) - origin,
            transform.transform_location(ue.Vector(*leave, 0) * 100) - origin, WORLD, False)
    actor.outline.update_spline()


def tee_rectangle(definition):
    center, half = definition.level_tee_center_m, definition.level_tee_half_size_m
    return [center.x - half.x, center.y - half.y, center.x + half.x, center.y + half.y]


def seed(area):
    """The drawn boundaries the map lacks: fairway, green and bunkers from the terrain regions they replace, and a tee
    box on the level tee. The collars and first cuts follow the standard and appear on the next regeneration."""
    existing = {a.surface_kind for a in boundaries()}
    definition = area.definition
    regions = {str(r.name): list(r.outline_m) for r in definition.regions}
    x0, y0, x1, y1 = tee_rectangle(definition)
    outlines = {name: [(p.x, p.y) for p in regions[name]] for name in REQUIRED if name in regions}
    if x1 - x0 > 0.1 and y1 - y0 > 0.1:
        outlines['TeeBox'] = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    created = []
    try:
        for name in DRAWN:
            if KINDS[name] in existing or name not in outlines:
                continue
            actor = spawn(area, name)
            created.append(actor)
            if name == 'TeeBox':
                # Square corners: linear points keep the rectangle.
                actor.seed_outline(area, [ue.Vector2D(*p) for p in outlines[name]])
                for i in range(actor.outline.get_number_of_spline_points()):
                    actor.outline.set_spline_point_type(i, ue.SplinePointType.LINEAR, False)
                actor.outline.update_spline()
            else:
                write_ring(area, actor, fit_ring(outlines[name]))
            ue.log(f'Training {name}: {actor.outline.get_number_of_spline_points()} handles from {len(outlines[name])} vertices')
    except Exception:
        for actor in created:
            ue.get_editor_subsystem(ue.EditorActorSubsystem).destroy_actor(actor)
        raise
    return created


def grouped():
    """Every boundary by name, in label order."""
    names = {kind: name for name, kind in KINDS.items()}
    found = {name: [] for name in KINDS}
    for actor in boundaries():
        found[names[actor.surface_kind]].append(actor)
    for actors in found.values():
        actors.sort(key=lambda a: str(a.get_actor_label()))
    missing = [LABELS.get(name, name) for name in REQUIRED if not found[name]]
    if missing:
        raise ValueError(f'The level needs at least one {", ".join(missing)} boundary; duplicate one, undo the delete, '
                         'or run TrainingSplines.py --seed')
    return found


def sample(area, actor):
    """The boundary as a ring in terrain metres."""
    spline = actor.outline
    if not spline.is_closed_loop() or spline.get_number_of_spline_points() < 3:
        raise ValueError(f'{actor.get_actor_label()}: a boundary needs a closed loop with at least three points')
    transform = area.get_actor_transform()
    points = spline.convert_spline_to_poly_line(WORLD, SAMPLE_TOLERANCE_CM2)
    ring = [(p.x / 100, p.y / 100) for p in (transform.inverse_transform_location(p) for p in points)]
    if math.dist(ring[0], ring[-1]) < 0.001:
        ring.pop()
    return ring


def centre(area, actor):
    transform = area.get_actor_transform()
    spline = actor.outline
    count = max(spline.get_number_of_spline_points(), 1)
    points = [transform.inverse_transform_location(spline.get_location_at_spline_point(i, WORLD)) for i in range(count)]
    return (sum(p.x for p in points) / count / 100, sum(p.y for p in points) / count / 100)


def faces_json(definition):
    return [{'kind': str(face.kind), 'loops': [[(p.x, p.y) for p in loop.points_m] for loop in face.loops]}
            for face in definition.boundary_faces]


def boundary_faces(definition, faces):
    regions = {}
    for region in definition.regions:
        regions.setdefault(str(region.name), region.surface)
    surfaces = {kind: regions.get(region) for kind, region in KIND_REGIONS.items()}
    surfaces['first_cut'] = ue.load_asset(FIRST_CUT_SURFACE)
    surfaces['rough'] = definition.default_surface
    if not all(surfaces.values()):
        raise RuntimeError(f'Missing a boundary surface preset: {[k for k, v in surfaces.items() if not v]}')
    result = []
    for face in faces:
        loops = []
        for points in face['loops']:
            loop = ue.OpenGolfBoundaryLoop()
            loop.set_editor_property('points_m', [ue.Vector2D(x, y) for x, y in points])
            loops.append(loop)
        value = ue.OpenGolfBoundaryFace()
        value.set_editor_property('kind', face['kind'])
        value.set_editor_property('surface', surfaces[face['kind']])
        value.set_editor_property('loops', loops)
        result.append(value)
    return result


def layout(area, found, previous):
    """Run training_spline_layout.py under a Python with shapely: faces, region outlines, standard rings, changed boxes
    and the turf field."""
    definition = area.definition
    drawn = []
    for name, actors in found.items():
        for actor in actors:
            if name in DERIVED and actor.follows_standard():
                continue
            drawn.append({'name': name, 'label': str(actor.get_actor_label()), 'points': sample(area, actor)})
    low, high = definition.detail_minimum_m, definition.detail_maximum_m
    data = {'boundaries': drawn, 'tee': tee_rectangle(definition), 'detail': [low.x, low.y, high.x, high.y],
            'regions': [{'name': str(r.name), 'surface': turf.enum_name(r.surface.surface),
                         'outline': [(p.x, p.y) for p in r.outline_m]} for r in definition.regions],
            'default_surface': turf.enum_name(definition.default_surface.surface), 'previous': previous,
            'water': training_shore.mown_bank_outlines(definition.water_beds)}
    saved = HERE.parents[2] / 'Saved'
    with tempfile.TemporaryDirectory(dir=saved) as temporary:
        folder = Path(temporary)
        (folder / 'input.json').write_text(json.dumps(data))
        env = os.environ.copy()
        env['PYTHONPATH'] = str(saved / 'TrainingSplinePython') + os.pathsep + env.get('PYTHONPATH', '')
        process = subprocess.run([os.environ.get('OPEN_GOLF_NUMPY_PYTHON', 'python'), str(HERE / 'training_spline_layout.py'),
                                  str(folder)], capture_output=True, text=True, env=env)
        if process.returncode:
            raise RuntimeError(process.stderr.strip().splitlines()[-1] if process.stderr.strip() else 'Layout failed')
        result = json.loads((folder / 'layout.json').read_text())
        for suffix in ('.tga', '.json'):
            target = turf.FIELD_SOURCE.with_suffix(suffix)
            shutil.copyfile(folder / target.name, target)
    return result


def new_regions(definition, result):
    """The definition's regions from the layout's: each piece takes its kind's first region's settings."""
    templates = {}
    for region in definition.regions:
        templates.setdefault(str(region.name), region)
    regions = []
    for entry in result['regions']:
        template = templates.get(entry['name']) or templates[entry['base']]
        region = ue.OpenGolfTerrainRegion()
        region.set_editor_property('name', entry['name'])
        region.set_editor_property('surface', template.surface)
        region.set_editor_property('spacing_m', template.spacing_m)
        region.set_editor_property('outline_m', [ue.Vector2D(x, y) for x, y in entry['outline']])
        regions.append(region)
    return regions


def place_rings(area, found, rings):
    """Writes each standard ring to the following actor whose outline lies nearest, adding actors where there are more
    rings than following actors. Returns the following actors left with no ring."""
    left = []
    for name, entries in rings.items():
        following = [a for a in found[name] if a.follows_standard()]
        labels = {str(a.get_actor_label()) for a in boundaries()}
        for entry in entries:
            if following:
                actor = min(following, key=lambda a: math.dist(centre(area, a), entry['center']))
                following.remove(actor)
            else:
                index = next(i for i in range(1000) if label(name, i) not in labels)
                actor = spawn(area, name, index)
                labels.add(label(name, index))
                found[name].append(actor)
            write_ring(area, actor, entry['handles'])
            actor.mark_drawn_from_standard()
        left += following
    for actor in left:
        ue.log_warning(f'{actor.get_actor_label()} follows the standard but has no green or fairway to ring, so it builds '
                       'nothing; delete it, or clear Follow Standard and draw it by hand')
    return left


def bed_boxes(definition):
    """Each lake bed's plan bounds with its bare shore in terrain metres, as (x0, y0, x1, y1) like the layout's changed
    boxes. A natural bank's reach out to its slope and the rough band round it, which the turf grows in as round play."""
    result = []
    for bed in definition.water_beds:
        points = [(p.x, p.y) for p in bed.outline_m]
        if points:
            xs, ys = zip(*points)
            reach = max(bed.shore_min_width_m, bed.shore_max_width_m)
            if bed.natural_bank:
                reach = max(reach, bed.bank_slope_width_m, training.ROUGH_BAND_M)
            result.append((min(xs) - reach, min(ys) - reach, max(xs) + reach, max(ys) + reach))
    return result


def build(area, previous=None):
    """Steps 1 to 3: faces, ground meshes, regions and rings. Returns the layout and the boundaries' state after it."""
    world = editor_world()
    if any(a and a.actor_has_tag(PENDING_GRASS_TAG) for a in area.generated_actors):
        raise RuntimeError('A grass bake is pending. Wait for it to finish before regenerating.')
    definition = area.definition
    found = grouped()
    # The water bodies' lake beds are carved into the ground built below (AOpenGolfWaterBody), and saved with the
    # definition before the layout reads their bank styles.
    beds_before = bed_boxes(definition)
    beds_changed = ue.OpenGolfTerrainBuilder.sync_water_beds(area)
    if beds_changed:
        ue.log(f'Training water: {len(definition.water_beds)} lake bed(s) carved')
        # The beds no longer match the ground built from them, so a run that stops before the ground is rebuilt is
        # redone in full.
        area.stamp_boundary_state('')
    result = layout(area, found, previous)
    original = (list(definition.regions), list(definition.boundary_faces))
    # From here until stamp() the turf is drawn from no known state, so a run that stops part way is redone in full.
    area.stamp_boundary_state('')
    definition.modify()
    definition.set_editor_property('regions', new_regions(definition, result))
    definition.set_editor_property('boundary_faces', boundary_faces(definition, result['faces']))
    if turf.mask_spec(definition) != result['spec']:
        definition.set_editor_property('regions', original[0])
        definition.set_editor_property('boundary_faces', original[1])
        raise RuntimeError('The turf field does not match the new regions; nothing changed')
    # The ground moved under the old and the new water, whether or not any boundary did: its grass is placed again.
    if beds_changed and result.get('changed') is not None:
        result['changed'] = list(result['changed']) + beds_before + bed_boxes(definition)
    if ue.OpenGolfTerrainBuilder.build_boundary_surfaces(area, generated()) is None:
        definition.set_editor_property('regions', original[0])
        definition.set_editor_property('boundary_faces', original[1])
        raise ValueError('Training boundary ground failed; nothing changed. See the Output Log.')
    place_rings(area, found, result['rings'])
    turf.write_course_spec(definition)
    # Taken after the rings are written, so the rings the standard redraws do not count as an edit. Stamped only once
    # every later step has worked.
    state = ue.OpenGolfSurfaceBoundary.state_fingerprint(world)
    areas = {}
    for face in result['faces']:
        outer = face['loops'][0]
        areas[face['kind']] = areas.get(face['kind'], 0) + abs(sum(
            a[0] * b[1] - b[0] * a[1] for a, b in zip(outer, outer[1:] + outer[:1]))) / 2
    ue.log(f'Training boundaries: {len(result["faces"])} faces, {len(result["regions"])} regions, standard rings '
           f'{ {n: len(r) for n, r in result["rings"].items()} }; outer areas m2: { {k: round(v, 1) for k, v in areas.items()} }')
    return result, state


def save_surfaces(area):
    """The turf field, rough mask and water's bare shore from the new regions and beds, and the terrain definition,
    saved."""
    import BuildSavannaGround as ground
    definition = area.definition
    ground.refresh_course_mask(definition)
    with turf.s.course_helpers('/OpenGolfSavanna', turf.turf.CONTENT, turf.turf.OWNER):
        turf.import_field(definition)
        turf.shading.configure_field_all(area, turf.turf.SOURCE)
        shore = training_shore.refresh(definition)
        if shore:
            ue.log(f'Training shore baked over {shore[2]:.1f} x {shore[3]:.1f} m')
    if not ue.EditorAssetLibrary.save_loaded_asset(definition):
        raise RuntimeError('Could not save the terrain definition')


def stamp(area, state):
    """Records that the turf is drawn from state, as the last step of a regeneration that worked, and saves the
    definition with it. The area's copy is saved with the map."""
    area.stamp_boundary_state(state)
    try:
        if not ue.EditorAssetLibrary.save_loaded_asset(area.definition):
            raise RuntimeError('Could not save the terrain definition')
    except Exception:
        area.stamp_boundary_state('')
        raise


def finished_last(area):
    """Whether the last regeneration finished. Only then does the grass match the definition's faces, so that an edit
    can re-place just the grass it changed."""
    state = area.get_editor_property('boundary_state_fingerprint')
    return bool(state) and state == area.definition.get_editor_property('boundary_state_fingerprint')


def fold_edges(area):
    edges = ue.OpenGolfTerrainBuilder.apply_boundary_grass_edges(area, training.ROUGH_RISE_M)
    if edges is None:
        raise RuntimeError('Boundary grass edges failed; see the Output Log')


def boxes(changed):
    result = []
    for x0, y0, x1, y1 in changed:
        value = ue.Box2D()
        value.set_editor_property('min', ue.Vector2D(x0, y0))
        value.set_editor_property('max', ue.Vector2D(x1, y1))
        value.set_editor_property('is_valid', True)
        result.append(value)
    return result


def report(succeeded, message, state='', unsaved=False):
    runner = subsystem()
    if runner:
        runner.regeneration_finished(succeeded, message, state, unsaved)
    if succeeded:
        ue.log(message)
    else:
        ue.log_error(message)


def rebuild_grass(area, state, automatic, begun, surfaces_saved=False):
    """Places and bakes all course grass, then folds the edges; the full rebuild also backs up and saves the map."""
    grass = [PRESETS + name for name in training.SAMPLE_PRESETS]
    boundary = area.boundary_grass_preset

    def before_save():
        if not surfaces_saved:
            save_surfaces(area)
        fold_edges(area)
        stamp(area, state)

    def finished():
        what = 'regenerated' if automatic else 'rebuilt and saved'
        report(True, f'Training turf {what} with all course grass in {time.time() - begun:.1f} s', state, automatic)

    # cleanup=[]: earlier builds stay on disk, so the backup the full rebuild makes can still be restored; the map save
    # removes the ones nothing uses (--saved).
    turf.course.apply(turf.open_map(), generated(), grass, boundary.get_path_name() if boundary else None, finished=finished,
                      cleanup=[], before_save=before_save, backup_map=not automatic, save_level=not automatic,
                      failed=lambda error: report(False, error))


def regenerate(automatic):
    """Rebuilds the open level's turf from its boundaries; automatic patches the grass where it can and leaves the map
    unsaved. Reports to the editor subsystem when it runs one."""
    runner = subsystem()
    if runner and runner.is_regenerating():
        ue.log_warning('A Training turf regeneration is already running; try again when it has finished')
        return
    begun = time.time()
    try:
        if runner:
            runner.regeneration_started('patching the edited squares' if automatic else 'full rebuild')
        area = turf.course.terrain_area(turf.open_map())
        check_turf_assets()
        if not automatic:
            ue.EditorLoadingAndSavingUtils.fully_load_assets([editor_world()])
            if not [a for a in boundaries() if a.surface_kind == KINDS['TeeBox']] and seed(area):
                ue.log('Training tee box added on the level tee')
        previous = faces_json(area.definition) if automatic and finished_last(area) else None
        result, state = build(area, previous)
        if not automatic:
            rebuild_grass(area, state, False, begun)
            return
        changed = result['changed']
        if changed is None:
            ue.log('Training turf: the grass was not placed from these boundaries before, or the last regeneration '
                   'did not finish, so all course grass is placed again')
            rebuild_grass(area, state, True, begun)
            return
        save_surfaces(area)
        if not changed:
            stamp(area, state)
            report(True, f'Training turf regenerated in {time.time() - begun:.1f} s; the ground kinds did not change',
                   state, True)
            return
        patched = ue.OpenGolfTerrainBuilder.patch_course_grass(area, boxes(changed), training.ROUGH_RISE_M)
        if patched is None:
            ue.log('Training turf: the grass patch did not apply (see above), so all course grass is placed again')
            rebuild_grass(area, state, True, begun, surfaces_saved=True)
            return
        squares, count, _ = patched
        stamp(area, state)
        report(True, f'Training turf regenerated in {time.time() - begun:.1f} s: {squares} squares, {count} blade '
                              'tiles placed again', state, True)
    except Exception as error:
        report(False, f'{error}')
        if not runner:
            raise


def after_save():
    """Removes generated ground and grass folders the saved map no longer uses."""
    import generated_folders
    generated_folders.remove_unreferenced(ue.EditorAssetLibrary, [generated()], log=ue.log)


if __name__ == '__main__':
    if '--seed' in sys.argv:
        seed(turf.course.terrain_area(turf.open_map()))
        if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
            raise RuntimeError('Could not save the boundary actors')
    elif '--saved' in sys.argv:
        after_save()
    else:
        regenerate('--auto' in sys.argv)
