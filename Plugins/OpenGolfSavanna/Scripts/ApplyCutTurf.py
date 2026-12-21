# SPDX-License-Identifier: MIT
"""The cut turf's shared course field and rough ground, for the level that is open.

    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCutTurf.py" --export-mask

writes the open level's course outlines to course-field.json; turf_mask.py bakes them into T_CourseSurfaceField.tga.
FixTurfTransitions.py and TrainingSplines.py import that field and build M_CutTurfRough from here.
"""
import argparse
import json
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import ApplyCourseGrass as course
import asset_naming as names
import BuildCutTurf as turf
import course_assets as a
import savanna_assets as s
import turf_field as field
import turf_palette as palette
import turf_shading as shading  # noqa: F401  TrainingSplines.py reads it from here.
import training_shore as shore

FIELD_SOURCE = turf.SOURCE / 'T_CourseSurfaceField.tga'
FIELD_SPEC = turf.SOURCE / 'course-field.json'


def open_map():
    """The open level's package, such as /TrainingRange/Course/L_TrainingRange."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    package = world.get_path_name().split('.')[0] if world else ''
    if not package or package.startswith('/Temp/'):
        raise RuntimeError('Open the level to work on, or save the new one first')
    return package


def generated_folder(map_path):
    """Where a level's generated turf goes: Generated beside the map (asset_naming.py)."""
    return f"{map_path.rsplit('/', 1)[0]}/{names.GENERATED}"


def enum_name(value):
    return str(value).split('.')[1].split(':')[0]


def mask_spec(definition):
    """Course outlines for turf_mask.py, which bakes them into the shared turf field."""
    regions = [{'surface':enum_name(r.surface.surface),'outline':[[p.x,p.y] for p in r.outline_m]}
               for r in definition.regions]
    if not any(r['surface']=='FAIRWAY' for r in regions):
        raise RuntimeError('The course needs a fairway outline for the turf field')
    return {'default_surface':enum_name(definition.default_surface.surface),'regions':regions}


def write_course_spec(definition):
    FIELD_SPEC.parent.mkdir(parents=True,exist_ok=True)
    FIELD_SPEC.write_text(json.dumps(mask_spec(definition),indent=2)+'\n')
    ue.log('OPEN_GOLF_COURSE_FIELD_EXPORTED '+str(FIELD_SPEC))


def duplicate(source, folder, name):
    path = a.asset_path(folder,name)
    result = a.check_owned(path)
    if result:
        return result
    result = a.TOOLS.duplicate_asset(name,a.MOUNT+'/'+folder,source)
    if not result:
        raise RuntimeError('Could not duplicate '+source.get_path_name())
    return a.save(result)


def import_field(definition):
    """Import the baked course field after checking it was made from the current outlines."""
    if not FIELD_SOURCE.exists() or not FIELD_SPEC.exists() or not FIELD_SOURCE.with_suffix('.json').exists():
        raise RuntimeError('Export the course outlines with --export-mask and bake them with turf_mask.py first')
    if json.loads(FIELD_SPEC.read_text()) != mask_spec(definition):
        raise RuntimeError('The course outlines changed: export and bake the course field again')
    texture = a.import_asset(str(FIELD_SOURCE),'CutTurf/Textures','T_CourseSurfaceField')
    # Uncompressed 8-bit channels keep the distance steps small; block compression would quantize the edges.
    for key,value in {'srgb':False,'compression_settings':ue.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP,
                       'mip_gen_settings':ue.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
                       'address_x':ue.TextureAddress.TA_CLAMP,'address_y':ue.TextureAddress.TA_CLAMP}.items():
        texture.set_editor_property(key,value)
    return a.save(texture)


def rough_material(source):
    """Savanna ground under the rough band; the shared field draws the rough and the fairway edge, and the savanna
    ground's own rough weight fades the rough out into the desert."""
    parent = duplicate(s.required('/OpenGolfSavanna/Ground/Materials/M_SavannaGround'),'CutTurf/Materials','M_CutTurfRough')
    ground = a.node(parent,ue.MaterialExpressionCustom,'GroundColor')
    weight = a.node(parent,ue.MaterialExpressionCustom,'RoughWeight')
    a.output(parent,field.field_color(parent,(ground,''),(weight,'')),ue.MaterialProperty.MP_BASE_COLOR)
    normal = a.custom(parent,'TurfFieldGroundNormal','return normalize(lerp(N,T,W));',
                      {'N':(a.node(parent,ue.MaterialExpressionCustom,'GroundNormal'),''),
                       'T':(field.surface_normal(parent, 'FirstCut'), ''), 'W':(field.field_coverage(parent),'')},
                      ue.CustomMaterialOutputType.CMOT_FLOAT3)
    a.output(parent,normal,ue.MaterialProperty.MP_NORMAL)
    rough_map = a.node(parent, ue.MaterialExpressionTextureSampleParameter2D, 'FirstCutRoughnessMap',
                       parameter_name='FirstCutRoughnessMap',
                       texture=ue.load_asset('/OpenGolfSavanna/CutTurf/Textures/FirstCut/T_TurfFirstCut_R'),
                       sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    a.connect(a.node(parent, ue.MaterialExpressionCustom, 'FirstCutReliefUV'), rough_map, 'UVs')
    roughness = a.custom(parent, 'TurfFieldGroundRoughness', 'return lerp(R,max(0.9,T),W);',
                        {'R': (a.node(parent, ue.MaterialExpressionCustom, 'GroundRoughness'), ''),
                         'T': (rough_map, 'R'), 'W': (field.field_coverage(parent), '')},
                        ue.CustomMaterialOutputType.CMOT_FLOAT1)
    a.output(parent, roughness, ue.MaterialProperty.MP_ROUGHNESS)
    # The water's bare shore lies over the turf (training_shore.py).
    shore.keep_shore(parent)
    a.finish_material(parent)
    instance = duplicate(source,'CutTurf/Materials','MI_TurfRough')
    a.MAT.set_material_instance_parent(instance,parent)
    for name,rgb in palette.ROUGH_UNDERLAY.items():
        a.MAT.set_material_instance_vector_parameter_value(instance,name,ue.LinearColor(*rgb,1.0))
    a.MAT.update_material_instance(instance)
    return a.save(instance)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__,formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--export-mask',action='store_true',required=True)
    parser.parse_args()
    write_course_spec(course.terrain_area(open_map()).definition)
