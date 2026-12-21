# SPDX-License-Identifier: MIT
"""Feathered round turf patches that any course can be painted with: import them and make their Foliage Mode foliage
types. The base game always cooks them (Config/DefaultGame.ini).

    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTurfCircles.py"

First export the round clumps from Blender (ExportCutTurf.build_source(source, shapes=('circle',)), then
ExportCutTurf.py --current). No map is needed, and none is changed.

The foliage types are /OpenGolfSavanna/CutTurf/FoliageTypes/<Family>/FT_Turf<Family>_Circle<NN>cm_<01-04>; see
Docs/TurfWorkflow.md for painting with them.
"""
import importlib
import json
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import BuildCutTurf as turf
import savanna_assets as s
import turf_foliage as foliage


def circle_entries(manifest):
    """The exported round clumps every foliage type needs, from export.json."""
    wanted = [spec['mesh'].rsplit('/', 1)[1] for spec in foliage.foliage_types()]
    exported = {entry['name']: entry for entry in manifest['meshes'] if entry.get('shape') == 'circle'}
    missing = [name for name in wanted if name not in exported]
    if missing:
        raise RuntimeError(f'Export the round clumps from Blender first; missing {", ".join(missing)}')
    return [exported[name] for name in wanted]


def foliage_factory():
    factory = getattr(ue, 'FoliageType_InstancedStaticMeshFactory', None)
    if factory is None:
        raise RuntimeError('This editor does not expose FoliageType_InstancedStaticMeshFactory to Python')
    return factory()


def foliage_type(spec):
    """One FoliageType asset, drawn like the scripted course grass: no collision, shadows or vertex motion."""
    asset = turf.a.load_or_create(spec['folder'], spec['name'], ue.FoliageType_InstancedStaticMesh, foliage_factory())
    values = {
        'mesh': s.required(spec['mesh']),
        'density': spec['density'], 'radius': spec['radius_cm'],
        'scaling': ue.FoliageScaling.UNIFORM, 'scale_x': ue.FloatInterval(*spec['scale']),
        'z_offset': ue.FloatInterval(*spec['z_offset_cm']),
        # A max angle of 0 aligns fully, so a clump lies on the slope it is painted on.
        'align_to_normal': True, 'align_max_angle': 0.0, 'random_yaw': True, 'random_pitch_angle': 0.0,
        'ground_slope_angle': ue.FloatInterval(*spec['ground_slope_deg']),
        'cull_distance': ue.Int32Interval(*spec['cull_distance_cm']),
        'cast_shadow': False, 'cast_dynamic_shadow': False, 'cast_static_shadow': False, 'cast_contact_shadow': False,
        'evaluate_world_position_offset': False, 'enable_density_scaling': False, 'use_as_occluder': False,
    }
    for key, value in values.items():
        asset.set_editor_property(key, value)
    return turf.a.save(asset)


def apply():
    global turf, foliage
    foliage = importlib.reload(foliage)
    turf = importlib.reload(turf)
    entries = circle_entries(json.loads((turf.SOURCE / 'export.json').read_text()))
    instances = {family: s.required(f'{turf.shading.MATERIALS}MI_Turf{family}Blades')
                 for family in {entry['family'] for entry in entries}}
    previous = turf.a.SOURCE
    try:
        with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER):
            turf.a.SOURCE = turf.SOURCE
            turf.import_meshes(entries, instances)
            for spec in foliage.foliage_types():
                foliage_type(spec)
    finally:
        turf.a.SOURCE = previous
    ue.log(f'OPEN_GOLF_TURF_CIRCLES_COMPLETE foliage_types={len(foliage.foliage_types())}')


if __name__ == '__main__':
    apply()
