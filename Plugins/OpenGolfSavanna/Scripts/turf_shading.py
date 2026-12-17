# SPDX-License-Identifier: MIT
"""Wire the shared turf field into the cut-turf ground and blade materials, and configure their instances."""
import json
from pathlib import Path

import unreal as ue
import course_assets as a
import BuildTerrainAssets as terrain
import turf_field as field
import turf_palette as palette
import training_turf as training

MATERIALS = '/OpenGolfSavanna/CutTurf/Materials/'
GROUND_FAMILIES = ('Fairway', 'Collar', 'Green')
# Ground of Training's boundary kinds with no region of their own: the first cut's mesh (MI_TurfFirstCut, which plays as
# rough through DA_TurfFirstCut) draws the first cut tone (turf_field.FIXED_CUTS).
BOUNDARY_GROUND_FAMILIES = ('FirstCut',)
# The rough's ground is MI_TurfRough (ApplyCutTurf.py), so Rough has blades but no surface preset.
BLADE_FAMILIES = ('Fairway', 'Collar', 'Rough')
# Per-blade tone fades out before the instances cull, so the last visible blades match the ground.
BLADE_FADE = {'FadeStartCm': 400, 'FadeEndCm': 700, 'FadeJitterCm': 100}
# Base-to-tip gradient along BladeHeight red. These defaults leave a blade's colour unchanged.
BLADE_GRADIENT = {'BladeThatchTint': (1, 1, 1, 1), 'BladeTipTint': (1, 1, 1, 1), 'BladeTipAmount': 0,
                  'BladeBaseEnd': .35, 'BladeTipStart': .6}
# The Training turf sample's blade settings (training_turf.BLADES). These defaults keep the maintained blades as they
# were: straight-up normals, no per-blade hue or dry blades, never mowed. They act only while the sample is on.
BLADE_SAMPLE = {'BladeNormalUp': 1.0, 'BladeHueVariation': 0.0, 'BladeDryShare': 0.0, 'BladeZone': 0.0,
                'BladeEdgeJitterM': training.EDGE_JITTER_M, 'BladeRooted': 1.0}


def _rough_style_blades(family, fade):
    """The rough's thatch-to-tip gradient for a family drawn in its style, with that family's fade distances."""
    thatch, tip = palette.blade_tints(family)
    return {**fade, 'BladeThatchTint': (*thatch, 1), 'BladeTipTint': (*tip, 1),
            'BladeTipAmount': palette.ROUGH_BLADE['TipAmount'], 'BladeBaseEnd': palette.ROUGH_BLADE['BaseEnd'],
            'BladeTipStart': palette.ROUGH_BLADE['TipStart']}


# Per-family overrides of BLADE_FADE and BLADE_GRADIENT. The 50 mm rough reads farther than the short cuts; the
# fairway takes the rough's gradient (2026-11-26) but keeps the short cuts' fade for its 15 mm blades.
FAMILY_BLADES = {'Rough': _rough_style_blades('Rough', {'FadeStartCm': 800, 'FadeEndCm': 1400, 'FadeJitterCm': 200}),
                 'Fairway': _rough_style_blades('Fairway', BLADE_FADE),
                 **training.BLADES}
# Training's edge-folded copies look exactly like the maintained blades they copy.
FAMILY_BLADES.update({family: {**FAMILY_BLADES.get(base, {}), **training.EDGE_FOLDED_BLADES[family]}
                      for family, base in training.EDGE_FOLDED.items()})


def ground_finish(family):
    # Ground instances share the Fairway relief input, including the putting green.
    if family == 'Green':
        return {'FairwayReliefStrength': .34, 'Roughness': .94}
    return {'FairwayReliefStrength': .55, 'Roughness': .90}


def surface_color(material):
    """Course ground (fairway, collar, green meshes): the field, with the rough beyond the fairway."""
    return field.field_color(material)


# Families whose blades sample the turf texture by hex tiling, like the ground under them (turf_tiling.py): none. With
# the fairway and rough blades hex tiled too, slow-pan flicker in RangeTerrain View 9 (lower 40%, pixels changing by
# more than 16/255) rose from 19.2% to 22.6%, all of it in the near rows where the blades are; hex tiling the ground
# alone measured 19.6% (2026-11-26). The blades keep the single sample: the repeat lines are on the ground beyond
# the blades, and a blade fades to the field colour only within the near band.
BLADE_HEX_FAMILIES = ()


def blade_color(material):
    color = field.field_color(material, hex_families=BLADE_HEX_FAMILIES)
    vertices = a.node(material, ue.MaterialExpressionVertexColor, 'BladeVertexColor')
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    fade = a.custom(material, 'TurfBladeFade', 'float j=saturate(V.g)*J; return smoothstep(S+j,E+j,distance(P,C));',
                    {'P': (position, ''), 'V': (vertices, ''),
                     'C': (a.node(material, ue.MaterialExpressionCameraPositionWS, 'TurfCamera'), ''),
                     **{pin: (a.scalar(material, name, BLADE_FADE[name], 'Distance'), '')
                        for pin, name in (('S', 'FadeStartCm'), ('E', 'FadeEndCm'), ('J', 'FadeJitterCm'))}},
                    ue.CustomMaterialOutputType.CMOT_FLOAT1)
    gradient = {pin: (a.vector(material, name, BLADE_GRADIENT[name], 'Blade'), 'RGB')
                for pin, name in (('Th', 'BladeThatchTint'), ('Tip', 'BladeTipTint'))}
    gradient.update({pin: (a.scalar(material, name, BLADE_GRADIENT[name], 'Blade'), '')
                     for pin, name in (('TA', 'BladeTipAmount'), ('BE', 'BladeBaseEnd'), ('TS', 'BladeTipStart'))})
    gradient.update({pin: (a.scalar(material, name, BLADE_SAMPLE[name], 'Blade'), '')
                     for pin, name in (('HV', 'BladeHueVariation'), ('DS', 'BladeDryShare'))})
    # The gradient fades with the per-blade tone, so far blades still match the ground. With the Training sample on,
    # blades also turn yellower or bluer one by one and a few are dry straw.
    return a.custom(material, 'TurfBladeColor',
                    'float variation=lerp(0.90,1.10,V.g)*lerp(0.98,1.02,V.b);'
                    'float3 g=lerp(Th,1.0,smoothstep(0.0,max(BE,0.001),V.r));'
                    'g=lerp(g,Tip,TA*smoothstep(TS,1.0,V.r));'
                    'float on=Training.x>0.0?1.0:0.0;'
                    'float3 hue=lerp(float3(1.08,1.02,0.78),float3(0.9,1.0,1.15),frac(V.g*7.31+V.b*3.17));'
                    'float3 tint=lerp(1.0,hue,HV*on);'
                    'float dry=on*step(1.0-DS,frac(V.g*13.7+V.b*5.3));'
                    'tint=lerp(tint,float3(1.5,1.3,0.7),0.75*dry);'
                    'return C*lerp(variation*g*tint,1.0,F);',
                    {'C': (color, ''), 'V': (vertices, ''), 'F': (fade, ''), 'Training': field.training_gate(material),
                     **gradient},
                    ue.CustomMaterialOutputType.CMOT_FLOAT3)


def blade_normal(material):
    """World-space upward normals on both faces (the shimmer treatment). With the Training sample on, BladeNormalUp
    below 1 blends in each blade's own normal, turned towards the viewer, so blades catch the light one by one."""
    return a.custom(material, 'TurfBladeNormal',
                    'float3 up=float3(0,0,1);'
                    'float k=Training.x>0.0?saturate(K):1.0;'
                    'if (k>=0.999) return up;'
                    'return normalize(lerp(normalize(N)*S,up,k));',
                    {'N': (a.node(material, ue.MaterialExpressionVertexNormalWS, 'TurfBladeGeometryNormal'), ''),
                     'S': (a.node(material, ue.MaterialExpressionTwoSidedSign, 'TurfBladeSide'), ''),
                     'K': (a.scalar(material, 'BladeNormalUp', BLADE_SAMPLE['BladeNormalUp'], 'Blade'), ''),
                     'Training': field.training_gate(material)},
                    ue.CustomMaterialOutputType.CMOT_FLOAT3)


# Mowing by where a blade grows (Training sample): the course field at the blade's root decides its cut, with the
# ground's own edge wobble and a small per-blade jitter, so the line follows the field's smooth outlines. A blade
# outside its zone folds onto its root; the rough rises from Training.w of its height to full height over Training.z
# metres beyond the first cut (or the fringe). The offset never changes over time.
# Tiles of a boundary kind carry their kind's edge as lines (ApplyBoundaryGrassEdges, OpenGolfTerrainBoundaries.h):
# Edge 1 keeps blades inside both lines, 2 inside either, 3 is well inside. Those lines cut each blade exactly, with no
# jitter or wobble, and the rough rises from the lines Rise marks. Tiles without them (Edge 0, every other course) are
# mowed by the course field as before.
BLADE_MOWING_HLSL = '''if (Training.x<=0.0 || Zone<0.5) return float3(0,0,0);
float2 q=(Root.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));
float2 t=abs(L-TeeBox.xy)-TeeBox.zw;
float tb=(TeeBox.z>0&&TeeBox.w>0)?length(max(t,0))+min(max(t.x,t.y),0):100.0;
float k=1.0;
if (Edge>0.5)
{
    // Boundary tiles fold along their kind's own lines only: a tee box is a kind of its own.
    float e=100.0;
    if (Edge<2.5)
    {
        float sa=dot(A.xy,L)-A.z, sb=dot(B.xy,L)-B.z;
        bool both=Edge<1.5;
        if ((both?max(sa,sb):min(sa,sb))>0.0) return Off;
        float ra=fmod(Rise,2.0)>=0.5?-sa:100.0, rb=Rise>=1.5?-sb:100.0;
        e=min(e,both?min(ra,rb):max(ra,rb));
    }
    if (Zone>2.5) k=lerp(Training.w,1.0,smoothstep(0.0,max(Training.z,0.01),e));
    return (1.0-k)*Off;
}
float4 d=(S-0.5)*2*R;
d.xyz+=(N-0.5)*Wob;
float j=Jit*clamp((V.g-0.535)/0.415,-1.0,1.0);
float dx=d.x+j, dz=d.z+j;
float W=Training.y;
bool maintained=dz<0.0||d.w<0.0||tb<0.0;
bool fairway=dx<0.0&&!maintained;
bool firstCut=!maintained&&dx>=0.0&&max(dx-W,1.0-dz)<0.0;
bool rough=!maintained&&!fairway&&!firstCut;
if (Zone<1.5) k=fairway?1.0:0.0;
else if (Zone<2.5) k=firstCut?1.0:0.0;
else if (!rough) k=0.0;
else
{
    float e=min(min(dz<1.0?dx:dx-W,dz),tb);
    k=lerp(Training.w,1.0,smoothstep(0.0,max(Training.z,0.01),e));
}
return (1.0-k)*Off;'''


def boundary_edge(material):
    """A blade tile's edge lines from its per-instance custom data (OpenGolfTerrainBoundaries::EdgeDataFloats);
    zeros for instances without any."""
    def data(desc, cls, index):
        default = ue.LinearColor(0, 0, 0, 0) if cls is ue.MaterialExpressionPerInstanceCustomData3Vector else 0.0
        return a.node(material, cls, desc, data_index=index, const_default_value=default), ''
    return {'Edge': data('BladeEdgeMode', ue.MaterialExpressionPerInstanceCustomData, 0),
            'A': data('BladeEdgeLineA', ue.MaterialExpressionPerInstanceCustomData3Vector, 1),
            'B': data('BladeEdgeLineB', ue.MaterialExpressionPerInstanceCustomData3Vector, 4),
            'Rise': data('BladeEdgeRise', ue.MaterialExpressionPerInstanceCustomData, 7)}


def blade_mowing(material):
    """The Training sample's mowing fold, behind the UseBladeMowing static switch: the maintained blade instances
    compile with no vertex offset at all. Each mowed mesh stores its blade roots in UV1 and UV2 (ExportCutTurf.py); a
    mesh without them (BladeRooted 0, training_turf.EDGE_FOLDED) folds each vertex where it stands."""
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    root_xy = a.node(material, ue.MaterialExpressionTextureCoordinate, 'BladeRootUV', coordinate_index=1)
    root_z = a.node(material, ue.MaterialExpressionTextureCoordinate, 'BladeRootHeightUV', coordinate_index=2)
    rooted = a.scalar(material, 'BladeRooted', BLADE_SAMPLE['BladeRooted'], 'Blade')
    local = a.custom(material, 'BladeRootLocal', 'return K>0.5?float3(R.x,R.y,-H.x):float3(0,0,0);',
                     {'R': (root_xy, ''), 'H': (root_z, ''), 'K': (rooted, '')}, ue.CustomMaterialOutputType.CMOT_FLOAT3)
    offset = a.node(material, ue.MaterialExpressionTransform, 'BladeRootWorld',
                    transform_source_type=ue.MaterialVectorCoordTransformSource.TRANSFORMSOURCE_LOCAL,
                    transform_type=ue.MaterialVectorCoordTransform.TRANSFORM_WORLD)
    a.connect(local, offset, '')
    root = a.custom(material, 'BladeRootPosition', 'return P+O;', {'P': (position, ''), 'O': (offset, '')},
                    ue.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = field.field_inputs(material, position)
    uv = a.custom(material, 'BladeRootFieldUV',
                  'float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));'
                  'return saturate((L-B.xy)/max(B.zw,0.001));',
                  {'P': (root, ''), 'O': inputs['O'], 'F': inputs['F'],
                   'B': (a.vector(material, 'FieldBoundsM', (0, 0, 1, 1), field.GROUP), 'RGBA')},
                  ue.CustomMaterialOutputType.CMOT_FLOAT2)
    texture = field.field_texture()
    baked = texture.get_path_name().split('.')[0] == field.FIELD_PATH
    sample = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, 'BladeRootField',
                    parameter_name='CourseField', texture=texture,
                    sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR if baked
                    else ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    a.connect(uv, sample, 'UVs')
    wobble = a.custom(material, 'BladeRootWobble', terrain.value_noise(70, seed=3), {'P': (root, '')},
                      ue.CustomMaterialOutputType.CMOT_FLOAT1)
    mowing = a.custom(material, 'BladeMowing', BLADE_MOWING_HLSL,
                      {'S': (sample, 'RGBA'), 'R': inputs['R'], 'N': (wobble, ''), 'Wob': inputs['Wob'],
                       'V': (a.node(material, ue.MaterialExpressionVertexColor, 'BladeVertexColor'), ''),
                       'Jit': (a.scalar(material, 'BladeEdgeJitterM', BLADE_SAMPLE['BladeEdgeJitterM'], 'Blade'), ''),
                       'Root': (root, ''), 'O': inputs['O'], 'F': inputs['F'], 'TeeBox': inputs['TeeBox'],
                       'Zone': (a.scalar(material, 'BladeZone', BLADE_SAMPLE['BladeZone'], 'Blade'), ''),
                       'Training': field.training_gate(material), 'Off': (offset, ''), **boundary_edge(material)},
                      ue.CustomMaterialOutputType.CMOT_FLOAT3)
    switch = a.node(material, ue.MaterialExpressionStaticSwitchParameter, 'Param.UseBladeMowing',
                    parameter_name='UseBladeMowing', default_value=False, group='Blade')
    still = a.node(material, ue.MaterialExpressionConstant3Vector, 'BladeNoOffset', constant=ue.LinearColor(0, 0, 0, 0))
    a.connect(mowing, switch, 'True')
    a.connect(still, switch, 'False')
    return switch


def fringe_mask(material):
    """Clip the collar quads even on Nanite tiles with no root offsets or vertex motion.
    Interpolate both signed distances separately so corners stay sharp inside a triangle.
    Region-based courses have no tile lines and use the ground's green channel instead.
    """
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    inputs = field.field_inputs(material, position)
    edge = boundary_edge(material)
    lines = a.custom(material, 'FringeLines',
                     'float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));'
                     'return float3(dot(A.xy,L)-A.z,dot(B.xy,L)-B.z,Edge);',
                     {**{k: inputs[k] for k in ('P', 'O', 'F')}, **{k: edge[k] for k in ('A', 'B', 'Edge')}},
                     ue.CustomMaterialOutputType.CMOT_FLOAT3)
    interp = a.node(material, ue.MaterialExpressionVertexInterpolator, 'FringePixelLines')
    a.connect(lines, interp, '')
    return a.custom(material, 'FringeMask',
                    'if (D.z<0.5) return step(0.5,S.y);'
                    'if (D.z>2.5) return 1.0;'
                    'return step(D.z<1.5?max(D.x,D.y):min(D.x,D.y),0.0);',
                    {'D': (interp, ''), 'S': inputs['S']}, ue.CustomMaterialOutputType.CMOT_FLOAT1)


def enable_fringe_mask(instance):
    # Only the fringe pays for masked rendering. Course and Training children inherit it.
    overrides = instance.get_editor_property('base_property_overrides')
    overrides.set_editor_property('override_blend_mode', True)
    overrides.set_editor_property('blend_mode', ue.BlendMode.BLEND_MASKED)
    instance.set_editor_property('base_property_overrides', overrides)


def build_blade_material(material):
    """Rebuilt from an empty graph: upward world normals on both faces, high roughness and no vertex offset for the
    maintained blades; the Training sample's instances switch on per-blade normals and the static mowing fold."""
    a.MAT.delete_all_material_expressions(material)
    for key, value in {'two_sided': True, 'tangent_space_normal': False, 'used_with_instanced_static_meshes': True}.items():
        material.set_editor_property(key, value)
    a.output(material, blade_color(material), ue.MaterialProperty.MP_BASE_COLOR)
    a.output(material, blade_normal(material), ue.MaterialProperty.MP_NORMAL)
    a.output(material, blade_mowing(material), ue.MaterialProperty.MP_WORLD_POSITION_OFFSET)
    a.output(material, fringe_mask(material), ue.MaterialProperty.MP_OPACITY_MASK)
    a.output(material, a.scalar(material, 'Roughness', .94, 'Turf'), ue.MaterialProperty.MP_ROUGHNESS)
    a.output(material, a.scalar(material, 'Specular', .08, 'Turf'), ue.MaterialProperty.MP_SPECULAR)
    return a.finish_material(material)


def _set_vector(instance, name, values):
    a.MAT.set_material_instance_vector_parameter_value(instance, name, ue.LinearColor(*[float(v) for v in values]))


def field_settings(area, info):
    definition = area.definition
    origin, forward = area.get_actor_location(), area.get_actor_forward_vector()
    center, half = definition.get_editor_property('level_tee_center_m'), definition.get_editor_property('level_tee_half_size_m')
    low, high = info['minimum'], info['maximum']
    ranges = [limit for _, limit in info['channels']]
    if [surface for surface, _ in info['channels']] != ['FAIRWAY', 'GREEN', 'FRINGE', 'SAND']:
        raise RuntimeError('The course field channels do not match the turf shader; bake it again with turf_mask.py')
    return {'FieldBoundsM': (low[0], low[1], high[0] - low[0], high[1] - low[1]), 'FieldRangesM': ranges,
            'FieldOriginCm': (origin.x, origin.y, origin.z, 0), 'FieldForward': (forward.x, forward.y, 0, 0),
            'TeeBoxM': (center.x, center.y, half.x, half.y)}


def configure_training(instance):
    """The Training sample's one-hue tones and far rough shade, on any turf instance."""
    for name, rgb in training.TONES.items():
        _set_vector(instance, 'Training' + name, (*rgb, 1))
    for name, value in training.FAR_ROUGH.items():
        a.MAT.set_material_instance_scalar_parameter_value(instance, name, value)


def configure(instance, profiles, settings):
    configure_training(instance)
    for family, values in profiles.items():
        for name in field.SCALARS:
            if family != 'Fairway' and name in ('StripeContrast', 'StripePeriodCm'):
                continue
            a.MAT.set_material_instance_scalar_parameter_value(instance, family + name, values[name])
        for name in field.VECTORS:
            _set_vector(instance, family + name, values[name])
        a.MAT.set_material_instance_texture_parameter_value(instance, family + 'TurfTexture', values['TurfTexture'])
    return configure_field(instance, settings)


def configure_field(instance, settings, texture=None):
    """The course field and its placement, the only settings that follow the play outlines. Another course passes
    its own field texture (course_turf.py); without one, Training's field is used."""
    a.MAT.set_material_instance_texture_parameter_value(instance, 'CourseField', texture or field.field_texture())
    for name, value in settings.items():
        if isinstance(value, (tuple, list)):
            _set_vector(instance, name, value)
        else:
            a.MAT.set_material_instance_scalar_parameter_value(instance, name, value)
    for name, value in field.EDGES.items():
        a.MAT.set_material_instance_scalar_parameter_value(instance, name, value)
    a.MAT.update_material_instance(instance)
    return a.save(instance)


def _instances():
    names = [f'MI_Turf{f}' for f in GROUND_FAMILIES + BOUNDARY_GROUND_FAMILIES]
    names += [f'MI_Turf{f}Blades' for f in BLADE_FAMILIES] + ['MI_TurfRough']
    names += [name for name in training.INSTANCES.values() if a.LIB.does_asset_exist(MATERIALS + name)]
    for name in names:
        instance = ue.load_asset(MATERIALS + name)
        if not instance:
            raise RuntimeError(f'Missing {MATERIALS}{name}; run BuildCutTurf.py and ApplyCutTurf.py first')
        yield name, instance


def configure_field_all(area, source):
    """After the play outlines change: every cut-turf instance reads the newly baked field. The family profiles,
    which come from BakeCutTurf.py, are kept."""
    info = json.loads((Path(source) / 'T_CourseSurfaceField.json').read_text())
    settings = field_settings(area, info)
    return [name for name, instance in _instances() if configure_field(instance, settings)]


def configure_all(area, source):
    """Give every cut-turf ground, rough and blade instance the same field and family profiles."""
    info = json.loads((Path(source) / 'T_CourseSurfaceField.json').read_text())
    profiles, settings = field.profiles(source), field_settings(area, info)
    names = []
    for name, instance in _instances():
        names.append(name)
        configure(instance, profiles, settings)
        if name.endswith('Blades'):
            family = name[len('MI_Turf'):-len('Blades')]
            configure_blade(instance, family)
    return names


def configure_blade(instance, family):
    if family == 'Collar':
        enable_fringe_mask(instance)
    for key, value in {**BLADE_FADE, **BLADE_GRADIENT, **BLADE_SAMPLE, **FAMILY_BLADES.get(family, {})}.items():
        if isinstance(value, tuple):
            _set_vector(instance, key, value)
        else:
            a.MAT.set_material_instance_scalar_parameter_value(instance, key, value)
    a.MAT.set_material_instance_static_switch_parameter_value(instance, 'UseBladeMowing',
                                                              family in training.MOWED or family in training.EDGE_FOLDED)
    a.MAT.update_material_instance(instance)
    return a.save(instance)
