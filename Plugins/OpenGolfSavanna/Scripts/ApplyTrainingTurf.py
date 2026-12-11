# SPDX-License-Identifier: MIT
"""Apply the Training turf sample (training_turf.py) to /Game/UOpenGolf/Maps/L_SavannaRange.

Open the Training map with Play stopped, export the rooted meshes (the rough kit and the first cut) first:
    blender --background --python Plugins/OpenGolfSavanna/Scripts/blender/ExportCutTurf.py -- --rooted
then run, in this order (each step logs OPEN_GOLF_TRAINING_TURF_<STEP>_COMPLETE):
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --materials
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --meshes
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --placement
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --gate on
--placement places the rough named by training_turf.ROUGH (Primary or Deep, turf_roughs.py); both roughs' meshes,
instances and presets are built either way. To switch roughs, set ROUGH, then run --placement and --palette.
Calibrating tones and blade settings after editing training_turf.py or turf_roughs.py needs only:
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --palette
The rough the owner saved on 2026-11-30 under Training names is the kit's deep rough (identical meshes). Once nothing
refers to the Training-named copies, remove them (backed up first):
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --retire-training-rough
Contact shadows on the Training sun, so the cuts read as raised (saved with the map):
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --contact-shadows on|off
To judge it in the reference screenshot's late light (not saved; Play keeps Settings > Environment's time of day):
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --light reference|day
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingTurf.py" --grade on|off
--gate off shows the maintained palette, straight-up blade normals and unmowed blades over the sample's placement. A
full rollback restores the backup in Saved/TurfAssetBackups/<time>-before-training-sample.
"""
import argparse
import importlib
import json
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / 'blender'))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import turf_roughs as roughs  # noqa: E402
import training_turf as training  # noqa: E402
# The editor keeps imported modules between runs; every run reads the current settings (the kit first: Training reads
# it at import).
roughs = importlib.reload(roughs)
training = importlib.reload(training)

PRESETS = '/OpenGolfSavanna/CutTurf/Presets/'
MATERIALS = '/OpenGolfSavanna/CutTurf/Materials/'
BLADE_PARENT = MATERIALS + 'M_CutTurfBlades'
MESHES = '/OpenGolfSavanna/CutTurf/Meshes/'
# The rough the owner saved on 2026-11-30 under its Training names; the kit's RoughDeep and RoughDeepTuft hold identical
# meshes (blender/test_turf_rules.py pins them).
TRAINING_ROUGH_FOLDERS = (MESHES + 'RoughTraining', MESHES + 'RoughTuftTraining')
TRAINING_ROUGH_ASSETS = (MATERIALS + 'MI_TurfRoughTrainingBlades', MATERIALS + 'MI_TurfRoughTuftTrainingBlades',
                         PRESETS + 'DA_TurfRoughTrainingGrass', PRESETS + 'DA_TurfRoughTuftTrainingGrass')


def _modules():
    """Fresh copies of the turf modules, so edits to training_turf.py apply without restarting the editor."""
    global roughs, training
    roughs = importlib.reload(roughs)
    training = importlib.reload(training)
    # Dependencies first: BuildCutTurf binds turf_rules' FOOTPRINTS by name, so it must reload after turf_rules.
    for name in ('turf_rules', 'turf_palette', 'turf_tiling', 'turf_field', 'turf_shading', 'BuildCutTurf',
                 'ApplyCutTurf', 'FixTurfTransitions'):
        importlib.reload(importlib.import_module(name))
    import FixTurfTransitions as fix
    import ApplyCourseGrass as course
    import savanna_assets as s
    return fix, course, s


def _done(step, detail=''):
    ue.log(f'OPEN_GOLF_TRAINING_TURF_{step.upper()}_COMPLETE {detail}'.rstrip())


def _instances(fix, s):
    """Training's edge-folded blades inherit the matching maintained family's complete turf profile."""
    with s.course_helpers('/OpenGolfSavanna', fix.turf.CONTENT, fix.turf.OWNER):
        parent = s.required(BLADE_PARENT)
        instances = {}
        for family, name in training.INSTANCES.items():
            base = training.EDGE_FOLDED.get(family)
            blade_parent = s.required(MATERIALS + f'MI_Turf{base}Blades') if base else parent
            instance = fix.turf.a.material_instance('CutTurf/Materials', name, blade_parent)
            if base:
                fix.shading.configure_blade(instance, family)
            else:
                fix.turf.a.save(instance)
            instances[family] = instance
        return instances


def materials():
    """Rebuild the three turf materials with the sample's gate, tones, far rough shade, blade normals and mowing fold,
    then configure every turf instance (FixTurfTransitions.fix), the sample's blade instances included."""
    training.check()
    fix, _, s = _modules()
    with s.course_helpers('/OpenGolfSavanna', fix.turf.CONTENT, fix.turf.OWNER):
        fix.field.mowing_collection()
    _instances(fix, s)
    fix.fix(copy_assets=True)
    _done('materials', str(fix.statistics(fix.backup(False))))


def _root_check(mesh):
    """Each vertex plus its stored root offset must land on its blade's root: about one root per blade, at the sunk
    root height. A wrong axis or UV flip scatters the roots."""
    description = mesh.get_static_mesh_description(0)
    count = description.get_vertex_instance_count()
    roots, lowest = set(), []
    for index in range(count):
        instance = ue.VertexInstanceID()
        instance.set_editor_property('id_value', index)
        position = description.get_vertex_position(description.get_vertex_instance_vertex(instance))
        offset = description.get_vertex_instance_uv(instance, 1)
        height = description.get_vertex_instance_uv(instance, 2)
        root = (position.x + offset.x, position.y + offset.y, position.z - height.x)
        roots.add(tuple(round(v * 20) for v in root))  # half-millimetre cells
        lowest.append(root[2])
    return count, len(roots), min(lowest), max(lowest)


def meshes():
    """Import the rooted tiles and tufts (both roughs of the kit, their tufts and the first cut) from Blender's Rooted
    export with their blade instances, and check that the root UVs survived the import."""
    fix, _, s = _modules()
    source = fix.turf.SOURCE / 'Rooted'
    entries = json.loads((source / 'export.json').read_text())['meshes']
    expected = {family: 0 for family in training.BLADES}
    for entry in entries:
        expected[entry['family']] = expected.get(entry['family'], 0) + 1
    if set(expected) != set(training.BLADES) or min(expected.values()) == 0:
        raise RuntimeError(f'Export the rooted meshes from Blender first (ExportCutTurf.py --rooted; {expected})')
    instances = _instances(fix, s)
    previous = fix.turf.a.SOURCE
    try:
        with s.course_helpers('/OpenGolfSavanna', fix.turf.CONTENT, fix.turf.OWNER):
            fix.turf.a.SOURCE = source
            imported = fix.turf.import_meshes(entries, instances)
    finally:
        fix.turf.a.SOURCE = previous
    checks = {}
    for family in training.BLADES:
        name = sorted(n for n, e in ((e['name'], e) for e in entries) if e['family'] == family)[0]
        vertices, roots, low, high = _root_check(imported[name])
        checks[name] = {'vertices': vertices, 'roots': roots, 'root_z_cm': (round(low, 2), round(high, 2))}
        # Every blade has at least four vertices; a broken offset leaves nearly one root per vertex.
        if roots * 3 > vertices or high - low > .05:
            raise RuntimeError(f'{name}: blade roots do not line up after import ({checks[name]})')
    _done('meshes', f'imported={len(imported)} checks={json.dumps(checks)}')


def _enum(enum_class, name):
    return getattr(enum_class, name)


def presets():
    """Create or update the sample's vegetation presets (training_turf.PRESETS)."""
    fix, _, s = _modules()
    turf = fix.turf
    with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER):
        for name, settings in training.PRESETS.items():
            preset = turf.terrain.create_data(name, ue.OpenGolfVegetationPreset, 'CutTurf/Presets')
            preset.modify()
            # Every preset is written in full, so a setting dropped from training_turf.PRESETS returns to its default.
            values = {'kind': ue.OpenGolfVegetationKind.GROUND_COVER, 'seed': 1731, 'maximum_slope_deg': 35,
                      'scale_range': ue.Vector2D(1, 1), 'use_distance_surface': False, 'minimum_distance_from_play_m': 0,
                      'maximum_distance_from_play_m': 0, 'fairway_clearance_m': 0, 'edge_overlap_m': 0.0,
                      'edge_overlap_surfaces': [], 'boundary_kind': '', 'blade_material': None}
            pattern = settings.get('placement_pattern', 'TILED')
            values['placement_pattern'] = _enum(ue.OpenGolfPlacementPattern, pattern)
            for key, value in settings.items():
                if key in ('family', 'placement_pattern'):
                    continue
                if key in ('surface', 'distance_surface'):
                    value = _enum(ue.OpenFairwaySurface, value)
                elif key == 'edge_overlap_surfaces':
                    value = [_enum(ue.OpenFairwaySurface, surface) for surface in value]
                elif key == 'scale_range':
                    value = ue.Vector2D(*value)
                elif key == 'blade_material':
                    value = s.required(MATERIALS + value)
                values[key] = value
            family = settings['family']
            if family in ('Fairway', 'Collar'):
                # The maintained tiles, shared with other courses.
                values['tiles'] = list(s.required(PRESETS + f'DA_Turf{family}Grass').get_editor_property('tiles'))
            elif pattern == 'TILED':
                import turf_rules
                tiles = []
                for (size, depth), label in turf_rules.FOOTPRINTS[family]:
                    if size != depth:
                        continue
                    tile = ue.OpenGolfGrassTile()
                    tile.set_editor_property('size_m', size)
                    tile.set_editor_property('meshes', [s.required(
                        f'/OpenGolfSavanna/CutTurf/Meshes/{family}/SM_Turf{family}_{label}_{v}') for v in 'ABCD'])
                    tiles.append(tile)
                values['tiles'] = tiles
            else:
                import turf_rules
                values['meshes'] = [s.required(f'/OpenGolfSavanna/CutTurf/Meshes/{family}/'
                                               + turf_rules.circle_mesh_name(family, label, number))
                                    for _, label in turf_rules.TUFTS[family] for number in range(1, 5)]
            for key, value in values.items():
                preset.set_editor_property(key, value)
            turf.a.save(preset)
        # Shared presets the sample places but does not own take only their boundary kind.
        for name, kind in training.BOUNDARY_KINDS.items():
            if name not in training.PRESETS:
                preset = s.required(PRESETS + name)
                preset.modify()
                preset.set_editor_property('boundary_kind', kind)
                turf.a.save(preset)
        for name in training.UNBOUND_SHARED_PRESETS:
            preset = s.required(PRESETS + name)
            if str(preset.get_editor_property('boundary_kind')):
                preset.modify()
                preset.set_editor_property('boundary_kind', '')
                turf.a.save(preset)
    _done('presets', ' '.join(training.PRESETS))


def placement():
    """Place the sample's presets, with the rough training_turf.ROUGH names, on the Training terrain, bake and save the
    map (ApplyCourseGrass.apply)."""
    presets()
    fix, course, _ = _modules()
    area = course.terrain_area(fix.apply_turf.MAP)
    boundary = area.boundary_grass_preset
    paths = [PRESETS + name for name in training.SAMPLE_PRESETS]

    def finished():
        _done('placement', f'rough={training.ROUGH} ' + ' '.join(training.SAMPLE_PRESETS))

    course.apply(fix.apply_turf.MAP, fix.apply_turf.GENERATED, paths, boundary.get_path_name() if boundary else None,
                 finished=finished, cleanup=[])


def gate(on):
    fix, _, s = _modules()
    with s.course_helpers('/OpenGolfSavanna', fix.turf.CONTENT, fix.turf.OWNER):
        fix.field.set_training_gate(on)
    _done('gate', 'on' if on else 'off')


def palette():
    """Re-apply the sample's tones, far rough shade and blade settings, and the green's mottle, to every turf instance."""
    fix, _, s = _modules()
    with s.course_helpers('/OpenGolfSavanna', fix.turf.CONTENT, fix.turf.OWNER):
        names = []
        for name, instance in fix.shading._instances():
            fix.shading.configure_training(instance)
            fix.shading.configure_green_mottle(instance)
            if name.endswith('Blades'):
                fix.shading.configure_blade(instance, name[len('MI_Turf'):-len('Blades')])
            else:
                fix.turf.a.MAT.update_material_instance(instance)
                fix.turf.a.save(instance)
            names.append(name)
    _done('palette', ' '.join(names))


def retire_training_rough():
    """Delete the Training-named copies of the deep rough once nothing outside them refers to them. They are copied to
    Saved/TurfAssetBackups first."""
    fix, _, _ = _modules()
    library = ue.EditorAssetLibrary
    paths = [path.split('.')[0] for folder in TRAINING_ROUGH_FOLDERS if library.does_directory_exist(folder)
             for path in library.list_assets(folder, recursive=True, include_folder=False)]
    paths += [path for path in TRAINING_ROUGH_ASSETS if library.does_asset_exist(path)]
    if not paths:
        _done('retire_training_rough', 'nothing to retire')
        return
    retired = set(paths)
    outside = {}
    for path in paths:
        referencers = [str(r) for r in library.find_package_referencers_for_asset(path, False)]
        others = sorted(r for r in referencers if r.split('.')[0] not in retired)
        if others:
            outside[path] = others
    if outside:
        raise RuntimeError(f'The Training-named rough is still referenced; place the kit rough first: {outside}')
    folder = fix.backup(copy_assets=True, assets=paths)
    failed = [path for path in paths if not library.delete_asset(path)]
    for directory in TRAINING_ROUGH_FOLDERS:
        if library.does_directory_exist(directory) and not library.list_assets(directory, recursive=True):
            library.delete_directory(directory)
    if failed:
        raise RuntimeError(f'Could not delete {failed} (backup {folder})')
    _done('retire_training_rough', f'deleted={len(paths)} backup={folder}')


def _actors():
    return ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()


def light(reference):
    """The editor's light only: the environment's current settings, not its saved starting settings."""
    environment = next((a for a in _actors() if a.get_class().get_name() == 'OpenGolfEnvironment'), None)
    if not environment:
        raise RuntimeError('The Training map has no OpenGolfEnvironment')
    settings = environment.get_settings()
    settings.set_editor_property('daylight', training.REFERENCE_DAYLIGHT if reference else training.DAY_DAYLIGHT)
    settings.set_editor_property('automatic_time', False)
    environment.apply_settings(settings, True)
    _done('light', f'daylight={environment.get_settings().daylight}')


def contact_shadows(on):
    """The Training sun's contact shadows (training_turf.CONTACT_SHADOWS), saved with the map."""
    environment = next((a for a in _actors() if a.get_class().get_name() == 'OpenGolfEnvironment'), None)
    if not environment:
        raise RuntimeError('The Training map has no OpenGolfEnvironment')
    sun = environment.get_editor_property('sun')
    sun.modify()
    for key, value in (training.CONTACT_SHADOWS if on else training.NO_CONTACT_SHADOWS).items():
        sun.set_editor_property(key, value)
    # Re-register so the light's proxy picks up the new values without an editor restart.
    sun.set_visibility(False)
    sun.set_visibility(True)
    if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
        raise RuntimeError('Could not save the Training map')
    _done('contact_shadows', f'length={sun.get_editor_property("contact_shadow_length")} '
                             f'grass={sun.get_editor_property("contact_shadow_non_casting_intensity")}')


def grade(on):
    """An unbound post-process volume with the sample's grade (training_turf.GRADE), for judging only."""
    existing = [a for a in _actors() if a.get_actor_label() == training.GRADE_LABEL]
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    if not on:
        for actor in existing:
            actors.destroy_actor(actor)
        _done('grade', 'off')
        return
    volume = existing[0] if existing else actors.spawn_actor_from_class(ue.PostProcessVolume, ue.Vector(0, 0, 0))
    volume.set_actor_label(training.GRADE_LABEL)
    volume.set_editor_property('unbound', True)
    volume.set_editor_property('priority', 10.0)
    post = volume.get_editor_property('settings')
    for key, value in training.GRADE.items():
        post.set_editor_property('override_' + key, True)
        if key == 'white_temp':
            post.set_editor_property(key, value)
        else:
            post.set_editor_property(key, ue.Vector4(value, value, value, 1.0))
    volume.set_editor_property('settings', post)
    _done('grade', 'on')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--materials', action='store_true')
    action.add_argument('--meshes', action='store_true')
    action.add_argument('--presets', action='store_true')
    action.add_argument('--placement', action='store_true')
    action.add_argument('--palette', action='store_true')
    action.add_argument('--gate', choices=('on', 'off'))
    action.add_argument('--light', choices=('reference', 'day'))
    action.add_argument('--grade', choices=('on', 'off'))
    action.add_argument('--contact-shadows', choices=('on', 'off'))
    action.add_argument('--retire-training-rough', action='store_true')
    args = parser.parse_args()
    if ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_game_world():
        raise RuntimeError('Stop Play before applying the Training turf sample')
    if args.materials:
        materials()
    elif args.meshes:
        meshes()
    elif args.presets:
        presets()
    elif args.placement:
        placement()
    elif args.palette:
        palette()
    elif args.gate:
        gate(args.gate == 'on')
    elif args.light:
        light(args.light == 'reference')
    elif args.contact_shadows:
        contact_shadows(args.contact_shadows == 'on')
    elif args.retire_training_rough:
        retire_training_rough()
    else:
        grade(args.grade == 'on')
