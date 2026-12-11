# SPDX-License-Identifier: MIT
"""One world-space turf field shared by the course ground and the cut-turf blades.

Every ground material and the blades evaluate the same function of world position, so a seam
between two ground materials shows no change of colour and a blade matches the ground under it.
Layers, lowest first: rough, fairway first cut, fairway, bunker lip, green fringe, green, tee. The savanna ground
blends the rough out into the desert beyond the rough band. Signed
distances come from T_CourseSurfaceField (turf_mask.py); the square tee box is analytic. Each family mixes its mid tone
with drier and lusher patch tones (turf_palette.py) by world-space noise. The fairway and rough textures and the relief
normal map are hex tiled (turf_tiling.py), so their 50 cm repeat shows no straight lines down a fairway (2026-11-26).
"""
import json
from pathlib import Path

import unreal as ue
import asset_naming as names
import course_assets as a
import BuildTerrainAssets as terrain
import turf_palette as palette
import turf_tiling as tiling
import training_turf as training

FAMILIES = ('Fairway', 'Collar', 'Green', 'Tee', 'Rough')
# The fairway's first cut, no longer drawn (2026-11-23); drop_retired_nodes removes its field nodes.
RETIRED = ('FirstCut',)
MAPS = {'Tee': 'Collar'}  # The tee is finely cut, so it shares the collar's maps.
SCALARS = ('TextureSizeCm', 'DetailStrength', 'MacroStrength', 'StripeContrast', 'StripePeriodCm', 'HueAmount')
VECTORS = ('TargetColor', 'DryColor', 'LushColor', 'TextureMean')
DEFAULTS = {'TextureSizeCm': 50, 'DetailStrength': 1.35, 'MacroStrength': .15, 'StripeContrast': 0, 'StripePeriodCm': 400,
            'HueAmount': 1}
# The rough stretches its baked blade-to-gap contrast around the same mean, for the reference's dark gaps between
# blades (2026-11-20). The fairway takes the same stretch in the rough's style (2026-11-26) and keeps its mowing
# stripes. Lower DetailStrength first if either shimmers.
FAMILY_DEFAULTS = {'Fairway': {'StripeContrast': .06, 'DetailStrength': 2.0},
                   'Rough': {'DetailStrength': 2.0}}
# M_CutTurfRough used all 16 texture samplers (savanna ground, course field, first-cut relief) before the first-cut
# layer was removed; these families' textures use the shared wrap sampler instead of their own.
SHARED_SAMPLER = ('Rough',)
EDGES = {'MowEdgeM': .06, 'EdgeWobbleM': .03, 'LipWidthM': .25, 'LipShade': .8}
RETIRED_EDGES = ('FirstCutWidthM', 'FirstCutOuterEdgeM')
FIELD_PATH = '/OpenGolfSavanna/CutTurf/Textures/T_CourseSurfaceField'
PLACEHOLDER = '/OpenGolfSavanna/Shared/Textures/T_WhiteMask'
GROUP = 'Turf field'
MOWING_FOLDER = 'CutTurf/Materials'
MOWING_COLLECTION = names.join('MPC_', 'TurfMowing')
MOWING_HLSL = '''
float2 direction=Direction.xy;
float2 across=float2(-direction.y,direction.x);
float phase=dot((P.xy-Origin.xy)*0.01,across)/max(Width,0.01);
float stripeShape=2.0*smoothstep(-0.35,0.35,cos(3.14159265*phase))-1.0;
float resolved=1.0-smoothstep(0.08,0.45,fwidth(phase));
float along=clamp(2.0*dot(View.xy,direction),-1.0,1.0);
float shade=-Amount*saturate(stripeShape*along)*resolved;
band=lerp(band,min(band,shade),step(0.5,dot(direction,direction)));
if (Training.x>0.0)
{
    float lightWeight=0.5-0.5*stripeShape*along*resolved;
    float3 tone=lerp(Dark,Light,saturate(lightWeight));
    return lerp(base,tex,Detail)*(tone/max(T,0.001))*(1+(Bright-0.5)*Strength);
}
'''

# A ground mesh cut along a boundary draws one cut, whatever the field says: its edges are the mesh's own
# (OpenGolfTerrainBoundaries::GroundCut sets custom primitive data 0 on Training's boundary ground). Every other mesh
# reads 0 and keeps the field's edges, so other courses are unchanged. A tee box mesh draws the tee; the bunker lip
# shade and the fairway's mowing passes still come from the field.
FIXED_CUTS = {'rough': 1, 'first_cut': 2, 'fairway': 3, 'collar': 4, 'green': 5, 'teebox': 6}

# Signed distances in terrain metres (negative inside), then each layer's coverage. The tee box,
# fairway, collar and green edges are mowing lines.
FIELD_HLSL = '''float4 d=(S-0.5)*2*R;
float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));
float n=(N-0.5)*Wob; d.xyz+=n;
float ef=max(Mow,fwidth(d.x)), eg=max(Mow,fwidth(d.y)), ec=max(Mow,fwidth(d.z));
float fairway=1-smoothstep(-ef,ef,d.x);
float collar=1-smoothstep(-ec,ec,d.z);
float green=1-smoothstep(-eg,eg,d.y);
float lip=(1-smoothstep(0,max(LipW,0.001),d.w))*smoothstep(-0.02,0.02,d.w);
float2 t=abs(L-TeeBox.xy)-TeeBox.zw; float tb=length(max(t,0))+min(max(t.x,t.y),0);
float et=max(Mow,fwidth(tb)); float tee=(TeeBox.z>0&&TeeBox.w>0)?1-smoothstep(-et,et,tb):0;
float firstCut=0;
if (Training.x>0.0)
{
    float outer=max(d.x-Training.y,1.0-d.z);
    float edge=max(Mow,fwidth(outer));
    firstCut=(1-smoothstep(-max(0.24,edge),edge,outer))*smoothstep(0.0,max(Mow,fwidth(d.w)),d.w);
}
if (Fixed>0.5)
{
    float cut=round(Fixed);
    firstCut=cut==2?1:0; fairway=cut==3?1:0; collar=cut==4?1:0; green=cut==5?1:0; tee=cut==6?1:0;
}
'''
COLOR_HLSL = FIELD_HLSL + '''float3 c=lerp(Base,FirstCut,firstCut);
c=lerp(c,Fairway,fairway);
c*=lerp(1,LipShade,lip);
c=lerp(c,Collar,collar);
c=lerp(c,Green,green);
return lerp(c,Tee,tee);'''
# Maintained turf on the rough ground: the fairway's mowing edge where it overlaps the rough mesh, and the tee.
COVERAGE_HLSL = FIELD_HLSL + 'return saturate(max(firstCut,max(fairway,tee)));'
# The Training sample's rough (training_turf.py): its one-hue tone and shade with distance. Never mow lines on rough.
ROUGH_SAMPLE_HLSL = '''float3 tint=Training.x>0.0?TrainingTone/max(T,0.001):1.0;
float3 c=lerp(base,tex,Detail)*(1+(Bright-0.5)*Strength)*tint;
if (Training.x>0.0)
    c*=lerp(1.0,FarShade,smoothstep(FarStart,max(FarEnd,FarStart+1.0),distance(P,Camera)));
return c;'''
# Collar (green fringe), green and tee take their one-hue tones while the sample is on.
TONE_SAMPLE_HLSL = '''float3 tint=Training.x>0.0?TrainingTone/max(T,0.001):1.0;
return lerp(base,tex,Detail)*(1+(Bright-0.5)*Strength)*tint;'''


def field_texture():
    return ue.load_asset(FIELD_PATH) or ue.load_asset(PLACEHOLDER)


def mowing_collection():
    """MowingDirection (written by the range) and the Training sample's TrainingTurf switch (saved here)."""
    path = f'/OpenGolfSavanna/{MOWING_FOLDER}/{MOWING_COLLECTION}'
    collection = ue.load_asset(path) if a.LIB.does_asset_exist(path) else None
    if not collection:
        collection = a.load_or_create(MOWING_FOLDER, MOWING_COLLECTION, ue.MaterialParameterCollection,
                                      ue.MaterialParameterCollectionFactoryNew())
    parameters = list(collection.get_editor_property('vector_parameters'))
    names = [str(p.get_editor_property('parameter_name')) for p in parameters]
    if names == ['MowingDirection', training.GATE_PARAMETER]:
        return collection
    if names not in ([], ['MowingDirection']):
        raise RuntimeError(f'{path} has unexpected parameters {names}')
    for name, default in (('MowingDirection', (0, 0, 0, 0)), (training.GATE_PARAMETER, training.GATE_OFF)):
        if name not in names:
            parameter = ue.CollectionVectorParameter()
            parameter.set_editor_property('parameter_name', name)
            parameter.set_editor_property('default_value', ue.LinearColor(*default))
            parameters.append(parameter)
    collection.set_editor_property('vector_parameters', parameters)
    return a.save(collection)


def set_training_gate(on):
    """Turn the Training turf sample on or off for every map that uses the collection (only the Training map)."""
    collection = mowing_collection()
    parameters = list(collection.get_editor_property('vector_parameters'))
    for parameter in parameters:
        if str(parameter.get_editor_property('parameter_name')) == training.GATE_PARAMETER:
            parameter.set_editor_property('default_value', ue.LinearColor(*(training.GATE_ON if on else training.GATE_OFF)))
    collection.set_editor_property('vector_parameters', parameters)
    return a.save(collection)


def _texture(path):
    texture = ue.load_asset(path)
    if not texture:
        raise RuntimeError(f'Missing turf texture {path}')
    # A Custom node samples a texture object as a plain Texture2D; a virtual texture would need its page table.
    if texture.get_editor_property('virtual_texture_streaming'):
        raise RuntimeError(f'{path} is a virtual texture; hex tiling samples ordinary textures only')
    return texture


def _mowing_direction(material):
    return a.node(material, ue.MaterialExpressionCollectionParameter, 'TurfMowingDirection',
                  collection=mowing_collection(), parameter_name='MowingDirection'), ''


def training_gate(material):
    return a.node(material, ue.MaterialExpressionCollectionParameter, 'TurfTrainingGate',
                  collection=mowing_collection(), parameter_name=training.GATE_PARAMETER), ''


def _training_tone(material, name):
    return a.vector(material, 'Training' + name, (*training.TONES[name], 1), GROUP), 'RGB'


TRAINING_TONE = {'Rough': 'Rough', 'Collar': 'Collar', 'Green': 'Green', 'Tee': 'Tee'}


def hex_tiled(material, desc, parameter, texture, sampler_type, code, inputs, output_type):
    """A texture parameter sampled by hex tiling (turf_tiling.py): a texture object keeps the parameter's name, so
    material instances override it as before, and one Custom node samples it."""
    source = a.node(material, ue.MaterialExpressionTextureObjectParameter, desc + 'Texture', parameter_name=parameter,
                    texture=texture, sampler_type=sampler_type, group=GROUP)
    return a.custom(material, desc, code, {'Tex': (source, ''), **inputs}, output_type)


def family_color(material, family, position, hue, bright, hex_families=tiling.HEX_TILED_FAMILIES):
    """One family's turf colour: its tone mixed towards drier or lusher patches, the texture's grain around that tone,
    brightness variation and stripes. hex_families sample their texture by hex tiling, so its 50 cm repeat shows no
    lines down a fairway."""
    def scalar(name):
        return (a.scalar(material, family + name, DEFAULTS[name], family), '')
    def color(name):
        return (a.vector(material, family + name, (.07, .15, .03, 1), family), 'RGB')
    uv = a.custom(material, family + 'FieldUV', 'return P.xy/max(S,1.0);',
                  {'P': (position, ''), 'S': scalar('TextureSizeCm')}, ue.CustomMaterialOutputType.CMOT_FLOAT2)
    maps = MAPS.get(family, family)
    path = f'/OpenGolfSavanna/CutTurf/Textures/{maps}/T_Turf{maps}_D'
    if family in hex_families:
        grain = (hex_tiled(material, family + 'HexColor', family + 'TurfTexture', _texture(path),
                           ue.MaterialSamplerType.SAMPLERTYPE_COLOR, tiling.color_hlsl(family in SHARED_SAMPLER),
                           {'UV': (uv, ''), 'M': color('TextureMean')}, ue.CustomMaterialOutputType.CMOT_FLOAT3), '')
    else:
        shared = ({'sampler_source': ue.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS}
                  if family in SHARED_SAMPLER else {})
        texture = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, family + 'FieldTexture',
                         parameter_name=family + 'TurfTexture', texture=_texture(path),
                         sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR, **shared)
        a.connect(uv, texture, 'UVs')
        grain = (texture, 'RGB')
    inputs = {'C': grain, 'P': (position, ''), 'Hue': (hue, ''), 'Bright': (bright, ''),
              'T': color('TargetColor'), 'Dry': color('DryColor'), 'Lush': color('LushColor'),
              'M': color('TextureMean'), 'HueAmount': scalar('HueAmount'),
              'Detail': scalar('DetailStrength'), 'Strength': scalar('MacroStrength')}
    code = palette.FAMILY_PATCH_HLSL + 'return lerp(base,tex,Detail)*(1+(Bright-0.5)*Strength);'
    if family == 'Fairway':
        inputs.update({
            'Direction': _mowing_direction(material),
            'Origin': (a.vector(material, 'FieldOriginCm', (0, 0, 0, 0), GROUP), 'RGB'),
            'View': (a.node(material, ue.MaterialExpressionCameraVectorWS, 'TurfMowingView'), ''),
            'Width': (a.scalar(material, 'FairwayMowingPassWidthM', 3.2, family), ''),
            'Amount': (a.scalar(material, 'FairwayMowingContrast', .20, family), ''),
            'Contrast': scalar('StripeContrast'), 'Period': scalar('StripePeriodCm'),
            'Light': _training_tone(material, 'FairwayLight'), 'Dark': _training_tone(material, 'FairwayDark'),
            'Training': training_gate(material),
        })
        code = palette.FAMILY_TONE_HLSL + MOWING_HLSL + palette.FAMILY_COLOR_RETURN_HLSL
    elif family == 'Rough':
        # Rough is never mown in lines (turf_roughs.MOW_LINES): the rough takes its tone and the far shade only.
        far = training.FAR_ROUGH
        inputs.update({
            'Training': training_gate(material), 'TrainingTone': _training_tone(material, 'Rough'),
            'Camera': (a.node(material, ue.MaterialExpressionCameraPositionWS, 'TurfCamera'), ''),
            'FarStart': (a.scalar(material, 'RoughFarShadeStartCm', far['RoughFarShadeStartCm'], family), ''),
            'FarEnd': (a.scalar(material, 'RoughFarShadeEndCm', far['RoughFarShadeEndCm'], family), ''),
            'FarShade': (a.scalar(material, 'RoughFarShade', far['RoughFarShade'], family), ''),
        })
        code = palette.FAMILY_PATCH_HLSL + ROUGH_SAMPLE_HLSL
    elif family in TRAINING_TONE:
        inputs.update(Training=training_gate(material), TrainingTone=_training_tone(material, TRAINING_TONE[family]))
        code = palette.FAMILY_PATCH_HLSL + TONE_SAMPLE_HLSL
        if family == 'Green':
            # Mixed-tone greens (2026-12-10): the green alone draws the mottle; the tee keeps its own look.
            inputs.update(green_mottle_inputs(material, position))
            code = palette.FAMILY_PATCH_HLSL + palette.GREEN_MOTTLE_HLSL + TONE_SAMPLE_HLSL
    return a.custom(material, family + 'FieldColor', code, inputs, ue.CustomMaterialOutputType.CMOT_FLOAT3)


def faded_noise(material, position, name, cell, seed):
    """Value noise over world XY with cells cell cm wide, fading to its neutral 0.5 as a cell shrinks under a pixel,
    so it cannot shimmer."""
    code = terrain.value_noise(cell, seed=seed).replace(
        'return lerp(lerp(v.x,v.y,f.x),lerp(v.z,v.w,f.x),f.y);',
        f'float n=lerp(lerp(v.x,v.y,f.x),lerp(v.z,v.w,f.x),f.y);'
        f'return lerp(n,0.5,smoothstep({cell * .25},{float(cell)},max(fwidth(P.x),fwidth(P.y))));')
    return (a.custom(material, name, code, {'P': (position, '')}, ue.CustomMaterialOutputType.CMOT_FLOAT1), '')


def green_mottle_inputs(material, position):
    """The green's mottle pins (turf_palette.GREEN_MOTTLE_HLSL): its four octaves, and its amounts and tints as
    parameters. The amounts default to 0, which draws the green exactly as before; turf_shading.configure sets them."""
    cells = palette.GREEN_PATCH_CELLS_CM + palette.GREEN_SPECKLE_CELLS_CM
    pins = {pin: faded_noise(material, position, 'GreenMottleNoise' + pin, cell, seed)
            for pin, cell, seed in zip(('Pa', 'Pb', 'Sa', 'Sb'), cells, palette.GREEN_MOTTLE_SEEDS)}
    pins.update({key: (a.scalar(material, palette.green_mottle_parameter(key), 0.0, 'Green'), '')
                 for key in palette.GREEN_MOTTLE_AMOUNTS})
    pins.update({key: (a.vector(material, palette.green_mottle_parameter(key), (1, 1, 1, 1), 'Green'), 'RGB')
                 for key in palette.GREEN_MOTTLE_TINTS})
    return pins


def field_inputs(material, position):
    origin = a.vector(material, 'FieldOriginCm', (0, 0, 0, 0), GROUP)
    forward = a.vector(material, 'FieldForward', (1, 0, 0, 0), GROUP)
    bounds = a.vector(material, 'FieldBoundsM', (0, 0, 1, 1), GROUP)
    uv = a.custom(material, 'TurfFieldUV',
                  'float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));'
                  'return (L-B.xy)/max(B.zw,0.001);',
                  {'P': (position, ''), 'O': (origin, 'RGBA'), 'F': (forward, 'RGBA'), 'B': (bounds, 'RGBA')},
                  ue.CustomMaterialOutputType.CMOT_FLOAT2)
    texture = field_texture()
    # The baked field is uncompressed vector data (linear colour); the placeholder is a mask.
    baked = texture.get_path_name().split('.')[0] == FIELD_PATH
    sample = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, 'TurfFieldSample',
                    parameter_name='CourseField', texture=texture,
                    sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR if baked
                    else ue.MaterialSamplerType.SAMPLERTYPE_MASKS)
    a.connect(uv, sample, 'UVs')
    wobble = a.custom(material, 'TurfEdgeWobble', terrain.value_noise(70, seed=3), {'P': (position, '')},
                      ue.CustomMaterialOutputType.CMOT_FLOAT1)
    inputs = {'S': (sample, 'RGBA'), 'R': (a.vector(material, 'FieldRangesM', (2.5, 1.5, 1.5, 1.5), GROUP), 'RGBA'),
              'P': (position, ''), 'O': (origin, 'RGBA'), 'F': (forward, 'RGBA'), 'N': (wobble, ''),
              'TeeBox': (a.vector(material, 'TeeBoxM', (0, 0, 2.5, 2.5), GROUP), 'RGBA'),
              'Training': training_gate(material)}
    names = {'Wob': 'EdgeWobbleM', 'Mow': 'MowEdgeM', 'LipW': 'LipWidthM', 'LipShade': 'LipShade'}
    inputs.update({pin: (a.scalar(material, name, EDGES[name], GROUP), '') for pin, name in names.items()})
    inputs['Fixed'] = (fixed_cut(material), '')
    return inputs


def fixed_cut(material):
    """FixedCut (FIXED_CUTS), read from the mesh's custom primitive data 0: zero on any mesh that sets none."""
    return a.node(material, ue.MaterialExpressionScalarParameter, 'Param.FixedCut', parameter_name='FixedCut',
                  default_value=0.0, group=GROUP, use_custom_primitive_data=True, primitive_data_index=0)


def patches(material, position):
    """World-space patch weights shared by every family: hue (dry to lush) and brightness, each in 0..1."""
    def noise(name, cell, seed):
        return faded_noise(material, position, name, cell, seed)
    octaves = {pin: noise('TurfHueNoise' + pin, cell, 11 + i)
               for i, (pin, cell) in enumerate(zip(('A', 'B', 'Cn'), palette.HUE_CELLS_CM))}
    hue = a.custom(material, 'TurfFieldHue', palette.HUE_HLSL, octaves, ue.CustomMaterialOutputType.CMOT_FLOAT1)
    bright = a.custom(material, 'TurfFieldBright', palette.BRIGHT_HLSL,
                      {'Macro': noise('TurfFieldMacro', 1900, 0), 'D': noise('TurfBrightNoise', palette.BRIGHT_CELL_CM, 14)},
                      ue.CustomMaterialOutputType.CMOT_FLOAT1)
    return hue, bright


def field_color(material, ground=None, weight=None, hex_families=tiling.HEX_TILED_FAMILIES):
    """The turf colour at this pixel; the rough lies beyond the fairway. ground and weight (0..1) are another
    ground beyond the rough band: the savanna ground keeps its desert where its rough weight falls to zero.
    hex_families are hex tiled (turf_tiling.py). A graph built before 2026-11-23 loses its first-cut layer's nodes
    here."""
    drop_retired_nodes(material, hex_families)
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    hue, bright = patches(material, position)
    colors = {family: (family_color(material, family, position, hue, bright, hex_families), '') for family in FAMILIES}
    base = colors.pop('Rough')
    if ground:
        if not weight:
            raise ValueError('A ground beyond the rough needs its rough weight')
        base = (a.custom(material, 'TurfRoughBand', 'return lerp(G,R,saturate(W));',
                         {'G': ground, 'R': base, 'W': weight}, ue.CustomMaterialOutputType.CMOT_FLOAT3), '')
    grain = a.node(material, ue.MaterialExpressionTextureSample, 'TrainingFirstCutGrain',
                   texture=_texture('/OpenGolfSavanna/CutTurf/Textures/FirstCut/T_TurfFirstCut_D'),
                   sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR,
                   sampler_source=ue.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
    uv = a.custom(material, 'TrainingFirstCutUV', 'return P.xy/50.0;', {'P': (position, '')},
                  ue.CustomMaterialOutputType.CMOT_FLOAT2)
    a.connect(uv, grain, 'UVs')
    rough_tones = {pin: (a.vector(material, 'Rough' + name, (.07, .15, .03, 1), 'Rough'), 'RGB')
                   for pin, name in (('T', 'TargetColor'), ('Dry', 'DryColor'), ('Lush', 'LushColor'))}
    first_cut = a.custom(material, 'TrainingFirstCutColor',
                         'float3 M=float3(0.04911,0.107635,0.025222);\n'
                         + palette.FAMILY_PATCH_HLSL
                         + '\nfloat3 tint = TrainingTone/max(T,0.001);'
                         + '\nreturn lerp(base,tex,0.65)*(1+(Bright-0.5)*Strength)*tint;',
                         {**rough_tones, 'TrainingTone': _training_tone(material, 'FirstCut'), 'C': (grain, 'RGB'),
                          'Hue': (hue, ''), 'Bright': (bright, ''),
                          'HueAmount': (a.scalar(material, 'RoughHueAmount', DEFAULTS['HueAmount'], 'Rough'), ''),
                          'Strength': (a.scalar(material, 'RoughMacroStrength', DEFAULTS['MacroStrength'], 'Rough'), '')},
                         ue.CustomMaterialOutputType.CMOT_FLOAT3)
    inputs = dict(field_inputs(material, position), Base=base, FirstCut=(first_cut, ''), **colors)
    return a.custom(material, 'TurfFieldColor', COLOR_HLSL, inputs, ue.CustomMaterialOutputType.CMOT_FLOAT3)


def field_coverage(material):
    """How much of this pixel is maintained turf (the fairway's edge or the tee) rather than the rough beyond."""
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    return a.custom(material, 'TurfFieldCoverage', COVERAGE_HLSL, field_inputs(material, position),
                    ue.CustomMaterialOutputType.CMOT_FLOAT1)


def retired_node_names():
    """Descriptions of the nodes the retired layers left in a ground material's graph. A material's own first-cut relief
    (FirstCutRelief*, FirstCutRoughnessMap) is still in use and is not listed."""
    names = set()
    for family in RETIRED:
        names.update(family + suffix for suffix in ('FieldUV', 'FieldTexture', 'FieldColor'))
        names.update(f'Param.{family}{name}' for name in SCALARS + VECTORS)
    return names | {'Param.' + name for name in RETIRED_EDGES + ('TrainingFirstCut', 'TrainingFirstCutDry', 'TrainingFirstCutLush')}


def replaced_node_names(hex_families=tiling.HEX_TILED_FAMILIES):
    """The single texture samples hex tiling replaced (2026-11-26), and the hex nodes of a family sampled singly
    again. A parameter name must not stay on two expressions."""
    names = {family + 'FieldTexture' for family in hex_families}
    names.update(f'{family}HexColor{suffix}' for family in FAMILIES if family not in hex_families
                 for suffix in ('', 'Texture'))
    return names


def drop_nodes(material, names):
    nodes = [node for node in a.MAT.get_material_expressions(material) if node.get_editor_property('desc') in names]
    for node in nodes:
        a.MAT.delete_material_expression(material, node)
    return len(nodes)


def drop_retired_nodes(material, hex_families=tiling.HEX_TILED_FAMILIES):
    """Delete the retired layers' unconnected nodes, so their parameters no longer show on the instances, and the
    samples hex tiling replaced."""
    # Only the fairway is mown in lines; the rough's mow lines (Training sample, removed 2026-11-30) are dropped too.
    stripes = {f'Param.{family}{setting}' for family in FAMILIES if family != 'Fairway'
               for setting in ('StripeContrast', 'StripePeriodCm', 'MowingPassWidthM', 'MowingContrast')}
    # Parameters of the first attempt at the Training turf (2026-11-30), replaced by the one-hue Training tones.
    stripes.update({'Param.TrainingFirstCut', 'Param.TrainingFirstCutDry', 'Param.TrainingFirstCutLush'})
    return drop_nodes(material, retired_node_names() | replaced_node_names(hex_families) | stripes)


def surface_normal(material, family, parameter=None):
    """World-aligned blade relief follows the ground slope and fades before it sparkles. Its 50 cm normal map is
    hex tiled like the colour, so the relief's lighting shows no repeat lines either. The uv node stays: the rough
    material's roughness map reads it."""
    # The single relief sample hex tiling replaced (2026-11-26) held this parameter's name.
    drop_nodes(material, {family + 'ReliefMap'})
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    uv = a.custom(material, family + 'ReliefUV', 'return P.xy/50.0;', {'P': (position, '')},
                  ue.CustomMaterialOutputType.CMOT_FLOAT2)
    relief = hex_tiled(material, family + 'ReliefHex', parameter or family + 'ReliefMap',
                       _texture(f'/OpenGolfSavanna/CutTurf/Textures/{family}/T_Turf{family}_N'),
                       ue.MaterialSamplerType.SAMPLERTYPE_NORMAL, tiling.relief_hlsl(), {'UV': (uv, '')},
                       ue.CustomMaterialOutputType.CMOT_FLOAT3)
    return a.custom(material, family + 'Relief',
                    'float f=1-smoothstep(400.0,1800.0,D);'
                    'float3 n=normalize(G); float3 p=float3(N.xy*S*f,0);'
                    'return normalize(n+p-n*dot(n,p));',
                    {'N': (relief, ''),
                     'G': (a.node(material, ue.MaterialExpressionVertexNormalWS, 'TurfGroundNormal'), ''),
                     'D': (a.node(material, ue.MaterialExpressionPixelDepth, 'TurfReliefDepth'), ''),
                     'S': (a.scalar(material, family + 'ReliefStrength', .55, family), '')},
                    ue.CustomMaterialOutputType.CMOT_FLOAT3)


def profiles(source):
    """Per-family parameter values: palette tones, and the colour bakes' measured means so each texture keeps its grain."""
    means_file = Path(source) / 'texture-means.json'
    if not means_file.exists():
        raise RuntimeError('BakeCutTurf.py must record texture-means.json before the turf field is configured')
    means = json.loads(means_file.read_text())
    result = {}
    for family in FAMILIES:
        maps = MAPS.get(family, family)
        values = dict(DEFAULTS, **FAMILY_DEFAULTS.get(family, {}), HueAmount=palette.HUE_AMOUNT[family],
                      MacroStrength=palette.MACRO_STRENGTH[family])
        tones = palette.PALETTE[family]
        values.update({'TargetColor': a.linear_color(tones['Mid']), 'DryColor': a.linear_color(tones['Dry']),
                       'LushColor': a.linear_color(tones['Lush'])})
        values['TextureMean'] = (*means[maps], 1.0)
        values['TurfTexture'] = ue.load_asset(f'/OpenGolfSavanna/CutTurf/Textures/{maps}/T_Turf{maps}_D')
        result[family] = values
    return result
