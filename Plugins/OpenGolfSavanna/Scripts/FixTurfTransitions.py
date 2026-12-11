# SPDX-License-Identifier: MIT
"""Blend the cut turf through the shared course field, without rebuilding terrain or grass.

    py "<project>/Plugins/OpenGolfSavanna/Scripts/FixTurfTransitions.py"
    py "<project>/Plugins/OpenGolfSavanna/Scripts/FixTurfTransitions.py" --mowing on
    py "<project>/Plugins/OpenGolfSavanna/Scripts/FixTurfTransitions.py" --rough-edge 1.2

The Training turf sample (first cut, the rough kit's tufted rough, crisp mowing edges) is applied by ApplyTrainingTurf.py.

Open /Game/UOpenGolf/Maps/L_SavannaRange with Play stopped. First export and bake the course field:
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCutTurf.py" --export-mask
    python3 Plugins/OpenGolfSavanna/Scripts/turf_mask.py \\
        Saved/AssetImport/OpenGolfSavanna/CutTurf/course-field.json \\
        Saved/AssetImport/OpenGolfSavanna/CutTurf/T_CourseSurfaceField.tga
The ground, rough and blade materials then evaluate one field, so seams and blades match the ground.
The field also draws the tee, and hex tiles the fairway and rough textures and the relief (turf_tiling.py).
Assets are backed up to Saved/TurfAssetBackups; with --no-backup they are replaced in place and only the shader
statistics are written, to Saved/Automation/CutTurf/<time>-turf-field.
"""
import argparse
from datetime import datetime, timezone
from pathlib import Path
import importlib
import json
import shutil
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import ApplyCourseGrass as course
import BuildCutTurf as turf
import ApplyCutTurf as apply_turf
import turf_field as field
import turf_palette as palette
import turf_shading as shading
import turf_tiling as tiling
import turf_roughs as roughs
import training_shore as shore
import savanna_assets as s

MATERIALS = ['/OpenGolfSavanna/CutTurf/Materials/M_CutTurfSurface', '/OpenGolfSavanna/CutTurf/Materials/M_CutTurfBlades',
             '/OpenGolfSavanna/CutTurf/Materials/M_CutTurfRough', field.FIELD_PATH]
INSTANCES = ['/OpenGolfSavanna/CutTurf/Materials/MI_Turf' + f for f in
             ('Fairway', 'Collar', 'Green', 'Rough', 'FairwayBlades', 'CollarBlades', 'RoughBlades')]
ROUGH_PRESET = '/OpenGolfSavanna/CutTurf/Presets/DA_TurfRoughGrass'
# The rough kit's blade presets (turf_roughs.py), either of which Training may place.
KIT_ROUGH_PRESETS = tuple('/OpenGolfSavanna/CutTurf/Presets/' + roughs.preset_names(key)[0] for key in roughs.ROUGHS)


def backup(copy_assets=True, assets=MATERIALS + INSTANCES):
    """The run's folder: a backup of the turf materials and instances, or only a results folder without copies."""
    stamp = datetime.now(timezone.utc).strftime('%Y%m%d-%H%M%S-%f')
    if not copy_assets:
        folder = PROJECT / 'Saved/Automation/CutTurf' / f'{stamp}-turf-field'
        folder.mkdir(parents=True, exist_ok=True)
        return folder
    folder = PROJECT / 'Saved/TurfAssetBackups' / f'{stamp}-before-turf-field'
    for path in assets:
        source = course.package_file(path, '.uasset')
        if source.exists():
            target = folder / (path.strip('/') + '.uasset')
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
    return folder


def statistics(folder):
    report = {}
    for path in MATERIALS[:3]:
        material = ue.load_asset(path)
        stats = ue.MaterialEditingLibrary.get_statistics(material)
        report[material.get_name()] = {'vertex_instructions': stats.num_vertex_shader_instructions,
                                       'pixel_instructions': stats.num_pixel_shader_instructions,
                                       'samplers': stats.num_samplers}
    (folder / 'shader-statistics.json').write_text(json.dumps(report, indent=2))
    return report


def mowing(enabled):
    area = course.terrain_area(apply_turf.MAP)
    actors = ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
    settings = [actor for actor in actors if actor.get_actor_label() == 'RangeSettings']
    if len(settings) != 1:
        raise RuntimeError('Expected one RangeSettings actor on the Training map')
    map_backup = course.backup(apply_turf.MAP, area.definition)
    collection = None
    if enabled:
        folder = backup(assets=MATERIALS[:3])
        with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER):
            a = turf.a
            collection = field.mowing_collection()
            surface, blades, rough = [s.required(path) for path in MATERIALS[:3]]
            a.output(surface, shading.surface_color(surface), ue.MaterialProperty.MP_BASE_COLOR)
            a.output(blades, shading.blade_color(blades), ue.MaterialProperty.MP_BASE_COLOR)
            ground = a.node(rough, ue.MaterialExpressionCustom, 'GroundColor')
            weight = a.node(rough, ue.MaterialExpressionCustom, 'RoughWeight')
            a.output(rough, field.field_color(rough, (ground, ''), (weight, '')), ue.MaterialProperty.MP_BASE_COLOR)
            field.field_coverage(rough)
            # The base colour output now skips the water's bare shore: lay it over again (training_shore.py).
            shore.keep_shore(rough)
            for material in (surface, blades, rough):
                a.finish_material(material)
        statistics(folder)
    settings[0].modify()
    settings[0].set_editor_property('turf_mowing', collection)
    if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
        raise RuntimeError('Could not save Training mowing settings')
    ue.log(f'OPEN_GOLF_MOWING_COMPLETE enabled={enabled} map_backup={map_backup}')


def rough_edge(width):
    area = course.terrain_area(apply_turf.MAP)
    presets = [preset.get_path_name().split('.')[0] for preset in area.course_grass_presets if preset]
    path = next((kit for kit in KIT_ROUGH_PRESETS if kit in presets), ROUGH_PRESET)
    if path not in presets:
        raise RuntimeError('Expected the Training rough preset before applying the edge taper')
    boundary = area.boundary_grass_preset
    folder = backup(assets=[path])
    preset = s.required(path)
    preset.modify()
    preset.set_editor_property('rough_edge_taper_m', width)

    def finished():
        with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER):
            turf.a.save(preset)
        ue.log(f'OPEN_GOLF_ROUGH_EDGE_COMPLETE width_m={width} backup={folder}')

    course.apply(apply_turf.MAP, apply_turf.GENERATED, presets, boundary.get_path_name() if boundary else None,
                 finished=finished, cleanup=[])


def fix(copy_assets=True):
    global turf, apply_turf, field, shading, palette, tiling
    # The palette and the hex tiling first: the field, shading and rough-ground builders read them when they run.
    palette = importlib.reload(palette)
    tiling = importlib.reload(tiling)
    field = importlib.reload(field)
    shading = importlib.reload(shading)
    turf = importlib.reload(turf)
    apply_turf = importlib.reload(apply_turf)
    area = course.terrain_area(apply_turf.MAP)
    if not hasattr(area.definition, 'level_tee_half_size_m'):
        raise RuntimeError('Rebuild and restart DebugGame with the square tee box before running this script')
    folder = backup(copy_assets)
    previous = turf.a.SOURCE
    try:
        with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER):
            turf.a.SOURCE = turf.SOURCE
            apply_turf.import_field(area.definition)
            parent = ue.load_asset('/OpenGolfSavanna/CutTurf/Materials/M_CutTurfSurface')
            turf.a.output(parent, shading.surface_color(parent), ue.MaterialProperty.MP_BASE_COLOR)
            parent.set_editor_property('tangent_space_normal', False)
            turf.a.output(parent, field.surface_normal(parent, 'Fairway', 'TurfNormal'), ue.MaterialProperty.MP_NORMAL)
            turf.a.finish_material(parent)
            turf.blade_material()
            apply_turf.rough_material(area.definition.default_surface.material)
            shading.configure_all(area, turf.SOURCE)
            for family in shading.GROUND_FAMILIES + shading.BOUNDARY_GROUND_FAMILIES:
                instance = ue.load_asset(shading.MATERIALS + 'MI_Turf' + family)
                strength = .18 if family == 'Green' else .55
                turf.a.MAT.set_material_instance_scalar_parameter_value(instance, 'FairwayReliefStrength', strength)
                turf.a.MAT.set_material_instance_scalar_parameter_value(instance, 'Roughness', .90)
                turf.a.MAT.update_material_instance(instance)
                turf.a.save(instance)
            if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
                raise RuntimeError('Could not save the map')
            ue.log('OPEN_GOLF_TURF_FIELD_COMPLETE ' + str(folder) + ' ' + str(statistics(folder)))
    finally:
        turf.a.SOURCE = previous


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--mowing', choices=('on', 'off'))
    action.add_argument('--rough-edge', type=float, metavar='METRES')
    parser.add_argument('--no-backup', action='store_true')
    args = parser.parse_args()
    if args.mowing:
        mowing(args.mowing == 'on')
    elif args.rough_edge is not None:
        if not 0 <= args.rough_edge < float('inf'):
            parser.error('--rough-edge needs a finite distance of zero or more metres')
        rough_edge(args.rough_edge)
    else:
        fix(copy_assets=not args.no_backup)
