# SPDX-License-Identifier: MIT
"""Training pond banks, with exposed wet soil at the waterline.

A water body's lip (LipWidthCm, AOpenGolfWaterBody) carves a bank inside its outline. Freeboard sets the height
above water at the lowest bank. A natural bank carries the adjacent turf to the lip. Other Training ponds have
a ring of first-cut grass (training_spline_layout.py). ShoreMinWidthCm and ShoreMaxWidthCm vary the soil under the
overhanging blades, wandering between the two along the edge. The terrain answers where that is
(UOpenGolfTerrainDefinition::ShoreDistance), so the grass keeps off it, and this module bakes the same distances into
T_TrainingShoreField for the rough ground's shader:

    R  signed distance from the shore's outer edge (negative on the shore or in the water)
    G  signed distance from the water's edge (negative in the water)
    B  the nearest water's level, high byte; A its low byte (16 bits over +-LEVEL_RANGE_M)

R and G are clamped to RANGE_M and stored as 0.5 + d / (2 * RANGE_M), like the course field (turf_mask.py). M_CutTurfRough
draws the shore as soil: a flat colour broken up by procedural noise, no texture, so nothing repeats. It is dry above
the water, wet (dark and glossy) within ShoreWetHeightM of it, stained by algae at the waterline, and under the water it
fades with depth to dark silt. The shore plays as the turf under it: only its look changes.

A natural bank (apply_natural_bank) is a maintained course pond: the turf runs round it as round play, rolls over a
short lip, and a bare face falls from it curving inward (BankSlopeWidthCm), steepest under the lip and easing out to the
water. The freeboard is the bank's height where the ground is lowest; the face stands BankFaceMinCm to BankFaceMaxCm
over the water at the outline. The shore's soil covers the face up to the lip.

The pure functions at the top run without Unreal (test_training_shore.py).
"""
import math
import struct

RANGE_M = 4.0
# Water levels (terrain metres) the field holds: 16 bits over +-100 m are 3 mm steps.
LEVEL_RANGE_M = 100.0
# Room past the widest shore, so the texture's clamped edge never reaches the band's soft edge.
MARGIN_M = 2.0
TEXEL_M = 0.1
MAX_TEXELS = 1024
TGA_HEADER = 18
FIELD_NAME = 'T_TrainingShoreField'
FAR_NAME = 'T_TrainingShoreFar'
TEXTURES = 'CutTurf/Textures'
FAR_PATH = f'/OpenGolfSavanna/{TEXTURES}/{FAR_NAME}'
# A course built in squares (course_turf.py) bakes its own field beside its turf textures.
COURSE_TEXTURES = 'Turf/Textures'
# The look, as material parameter defaults (sRGB hex colours); tune them on MI_TurfRough, parameter group Shore.
# The face's soil and stain are the reference photo's olive khaki (its 9A955A face, 807E4C waterline) at this turf's
# brightness.
COLORS = {'ShoreSoilColor': '4A4630',   # Dried mud on the face above the water.
          'ShoreAlgaeColor': '3E4226',  # The olive stain at the waterline.
          'ShoreSiltColor': '2B271F'}   # The bed, deep under the water.
LOOK = {'ShoreEdgeSoftM': 0.03,       # Half the width of the blend from turf to soil.
        'ShoreEdgeJitterM': 0.03,     # Small-scale wander of that edge, so it is ragged rather than drawn.
        'ShoreWetHeightM': 0.08,      # How far above the water the soil is wet.
        'ShoreWetDarken': 0.55,       # Wet soil's colour, as a share of dry soil's.
        'ShoreAlgaeHeightM': 0.05,    # Half the height of the algae stain, centred just above the waterline.
        'ShoreAlgaeAmount': 0.6,      # How strongly the stain tints the soil.
        'ShoreDryRoughness': 0.9,
        'ShoreWetRoughness': 0.3,
        'ShoreSiltStartM': 0.3,       # Depth inside the water's edge where the bed starts to turn to silt,
        'ShoreSiltEndM': 1.5,         # and where it is all silt.
        'ShoreGrain': 0.5}            # Brightness variation of the soil's fine (0.3 m) and broad (3 m) noise.
GROUP = 'Shore'


# How far under the water a natural bank's face levels out (FOpenGolfWaterBed::FaceFootM).
FACE_FOOT_M = 0.05
# A maintained course pond (real_golf_pond reference, 2026-12-10): the water 16 cm under the lowest turf on its edge,
# and 1.95 m deep. The turf rolls over a lip and a bare face curves inward from it over 17 cm to the waterline: about
# 52 degrees under the lip (62 where the ground stands 25 cm higher), easing to about 32 at the water. It stands 2-7 cm
# over the water at the outline, and the soil's edge under the lip wanders by up to 4 cm.
NATURAL_BANK = {'natural_bank': True, 'lip_width_cm': 0.0, 'freeboard_cm': 16.0, 'bank_slope_width_cm': 17.0,
                'bank_face_min_cm': 2.0, 'bank_face_max_cm': 7.0, 'shore_min_width_cm': 0.0,
                'shore_max_width_cm': 4.0, 'bed_depth_cm': 195.0}


def apply_natural_bank(body, settings=None):
    """Set the maintained pond profile on one water body and fit its level to the bank."""
    body.modify()
    for name, value in {**NATURAL_BANK, **(settings or {})}.items():
        body.set_editor_property(name, value)
    body.fit_level_to_banks()


def mown_bank_outlines(beds):
    """The terrain-metre outlines around which Training adds a first cut."""
    # An editor already open on the previous course module can still regenerate its existing mown banks.
    return [[(p.x, p.y) for p in bed.outline_m] for bed in beds if not getattr(bed, 'natural_bank', False)]


def field_grid(low, high, texel_m=TEXEL_M, margin_m=MARGIN_M, max_texels=MAX_TEXELS):
    """The baked grid round a shore's bounds ((x0, y0), (x1, y1), terrain metres): (low, high, width, height), grown
    by margin_m, with texels of about texel_m but never more than max_texels on a side."""
    if high[0] < low[0] or high[1] < low[1]:
        raise ValueError('The shore bounds are empty')
    low = (low[0] - margin_m, low[1] - margin_m)
    high = (high[0] + margin_m, high[1] + margin_m)
    width = max(1, min(max_texels, math.ceil((high[0] - low[0]) / texel_m)))
    height = max(1, min(max_texels, math.ceil((high[1] - low[1]) / texel_m)))
    return low, high, width, height


def encode(distance, range_m=RANGE_M):
    """One signed distance (metres) as a byte: 0.5 + d / (2 * range), clamped."""
    return max(0, min(255, round((0.5 + distance / (2 * range_m)) * 255)))


def decode(byte, range_m=RANGE_M):
    return (byte / 255 - 0.5) * 2 * range_m


def encode_level(level_m, range_m=LEVEL_RANGE_M):
    """A water level (terrain metres) as 16 bits, (high byte, low byte): 0.5 + level / (2 * range), clamped."""
    value = max(0, min(65535, round((0.5 + level_m / (2 * range_m)) * 65535)))
    return value >> 8, value & 0xff


def decode_level(high, low, range_m=LEVEL_RANGE_M):
    return ((high * 256 + low) / 65535 - 0.5) * 2 * range_m


def _header(width, height):
    # 32 bits with 8 of alpha, top-left origin.
    return struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, width, height, 32, 0x28)


def tga(values, width, height, range_m=RANGE_M):
    """A 32-bit TGA of the field: values holds (shore, water, level) per texel, row zero at the minimum Y and first in
    the file (top-left origin, as the course masks). R is the shore, G the water, B and A the level."""
    if len(values) != width * height * 3:
        raise ValueError(f'Expected {width * height * 3} values for a {width}x{height} field, got {len(values)}')
    pixels = bytearray(width * height * 4)
    for texel in range(width * height):
        high, low = encode_level(values[texel * 3 + 2])
        # TGA stores blue, green, red, alpha.
        pixels[texel * 4:texel * 4 + 4] = bytes((high, encode(values[texel * 3 + 1], range_m),
                                                 encode(values[texel * 3], range_m), low))
    return _header(width, height) + bytes(pixels)


def far_tga():
    """A 4x4 field that is far from any water everywhere, at level 0: the default where there is no shore."""
    high, low = encode_level(0.0)
    return _header(4, 4) + bytes((high, 0xff, 0xff, low)) * 16


# M_CutTurfRough's shore. S is the shore field (R shore, G water, B and A the level), N a 0..1 noise for the edge's
# wander, P the world position and O the terrain's origin (cm). Weights: soil, wet, silt, algae.
WEIGHTS_HLSL = '''float2 d=(S.rg-0.5)*2*Range;
float level=((round(S.b*255.0)*256.0+round(S.a*255.0))/65535.0-0.5)*2*LevelRange;
float h=(P.z-O.z)/100.0-level;
float n=(N-0.5)*Jitter;
float shore=1-smoothstep(-Soft,Soft,d.x+n);
float wet=1-smoothstep(0.0,max(WetH,0.005),h+0.5*n);
float algae=1-smoothstep(0.0,max(AlgaeH,0.005),abs(h-0.5*AlgaeH+0.3*n));
float silt=smoothstep(SiltStart,max(SiltEnd,SiltStart+0.01),-d.y);
return float4(shore,wet*shore,silt*shore,algae*shore);'''
COLOR_HLSL = '''float grain=1+Grain*((Fine-0.5)*0.8+(Broad-0.5)*1.2);
float3 soil=Soil*grain;
soil*=lerp(1.0,Darken,W.y);
soil=lerp(soil,Algae*grain,W.w*AlgaeAmount);
soil=lerp(soil,Silt,W.z);
return lerp(Base,soil,W.x);'''
ROUGHNESS_HLSL = 'return lerp(Base,lerp(Dry,WetRough,W.y),W.x);'
# Every node the shore lays in is named with one of these, so a rebuild can drop the last one's first (an earlier build
# sampled a mud texture; its nodes go with the rest).
NODE_PREFIXES = ('Shore', 'Param.Shore')


def _unreal():
    import unreal as ue
    return ue


def _assets():
    import importlib
    import sys
    from pathlib import Path
    here = Path(__file__).resolve().parent
    for path in (here, here.parents[1] / 'OpenGolfCourse/Scripts'):
        if str(path) not in sys.path:
            sys.path.insert(0, str(path))
    import course_assets as a
    import BuildTerrainAssets as terrain
    import savanna_assets as s
    return a, importlib.reload(terrain), s


def _project():
    from pathlib import Path
    return Path(_unreal().Paths.project_dir()).resolve()


def _import_field(a, path, name, folder=TEXTURES):
    ue = _unreal()
    texture = a.import_asset(str(path), folder, name)
    # Uncompressed 8-bit channels keep the distance steps small, as the course field.
    for key, value in {'srgb': False, 'compression_settings': ue.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP,
                       'mip_gen_settings': ue.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
                       'address_x': ue.TextureAddress.TA_CLAMP, 'address_y': ue.TextureAddress.TA_CLAMP}.items():
        texture.set_editor_property(key, value)
    return a.save(texture)


def far_texture():
    """T_TrainingShoreFar, made when missing (inside the OpenGolfSavanna helpers). Any course may point at it."""
    a, _, s = _assets()
    if _unreal().EditorAssetLibrary.does_asset_exist(FAR_PATH):
        return s.required(FAR_PATH)
    source = _project() / 'Saved/AssetImport/CourseMasks' / f'{FAR_NAME}.tga'
    source.parent.mkdir(parents=True, exist_ok=True)
    source.write_bytes(far_tga())
    return _import_field(a, source, FAR_NAME)


def drop_shore(material):
    """Removes every shore node from material, leaving its outputs on the turf. Returns how many it removed."""
    MAT = _unreal().MaterialEditingLibrary
    nodes = [node for node in MAT.get_material_expressions(material)
             if str(node.get_editor_property('desc')).startswith(NODE_PREFIXES)]
    for node in nodes:
        MAT.delete_material_expression(material, node)
    return len(nodes)


def keep_shore(material):
    """For the scripts that rewire M_CutTurfRough's outputs: lays the shore over them again, so a turf rebuild does not
    drop it."""
    return shore_material(material)


def shore_material(material):
    """Lays the shore over M_CutTurfRough's turf colour and roughness; the turf's normal is kept. The last shore's
    nodes are dropped first, so it can run again. Call inside the cut-turf helpers, after the turf field's nodes
    (TurfFieldColor, TurfFieldGroundNormal, TurfFieldGroundRoughness) are built."""
    ue = _unreal()
    a, terrain, _ = _assets()
    FLOAT1, FLOAT2, FLOAT3, FLOAT4 = (ue.CustomMaterialOutputType.CMOT_FLOAT1, ue.CustomMaterialOutputType.CMOT_FLOAT2,
                                      ue.CustomMaterialOutputType.CMOT_FLOAT3, ue.CustomMaterialOutputType.CMOT_FLOAT4)
    drop_shore(material)
    found = {node.get_editor_property('desc'): node for node in ue.MaterialEditingLibrary.get_material_expressions(material)}
    for name in ('TurfFieldColor', 'TurfFieldGroundNormal', 'TurfFieldGroundRoughness'):
        if name not in found:
            raise RuntimeError(f'{material.get_name()} has no {name} node; build the cut-turf rough first')
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition')
    # Terrain metres, as the course field's TurfFieldUV: the field's origin and forward are set on every turf instance.
    origin = a.vector(material, 'FieldOriginCm', (0, 0, 0, 0), 'Turf field')
    forward = a.vector(material, 'FieldForward', (1, 0, 0, 0), 'Turf field')
    bounds = a.vector(material, 'ShoreBoundsM', (0, 0, 1, 1), GROUP)
    uv = a.custom(material, 'ShoreFieldUV',
                  'float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));'
                  'return (L-B.xy)/max(B.zw,0.001);',
                  {'P': (position, ''), 'O': (origin, 'RGBA'), 'F': (forward, 'RGBA'), 'B': (bounds, 'RGBA')}, FLOAT2)
    # The shared clamp sampler: the rough ground already uses most of a material's 16.
    field = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, 'ShoreField', parameter_name='ShoreField',
                   texture=far_texture(), sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR,
                   sampler_source=ue.SamplerSourceMode.SSM_CLAMP_WORLD_GROUP_SETTINGS)
    field.set_editor_property('group', GROUP)
    a.connect(uv, field, 'UVs')
    scalar = {name: a.scalar(material, name, value, GROUP) for name, value in LOOK.items()}
    color = {name: a.vector(material, name, a.linear_color(hex_rgb), GROUP) for name, hex_rgb in COLORS.items()}

    def noise(name, cell_cm, seed):
        return a.custom(material, name, terrain.value_noise(cell_cm, seed=seed), {'P': (position, '')}, FLOAT1)

    weights = a.custom(material, 'ShoreWeights', WEIGHTS_HLSL,
                       {'S': (field, 'RGBA'), 'N': (noise('ShoreEdgeNoise', 25, 21), ''),
                        'P': (position, ''), 'O': (origin, 'RGBA'),
                        'Range': (a.scalar(material, 'ShoreRangeM', RANGE_M, GROUP), ''),
                        'LevelRange': (a.scalar(material, 'ShoreLevelRangeM', LEVEL_RANGE_M, GROUP), ''),
                        'Soft': (scalar['ShoreEdgeSoftM'], ''), 'Jitter': (scalar['ShoreEdgeJitterM'], ''),
                        'WetH': (scalar['ShoreWetHeightM'], ''), 'AlgaeH': (scalar['ShoreAlgaeHeightM'], ''),
                        'SiltStart': (scalar['ShoreSiltStartM'], ''), 'SiltEnd': (scalar['ShoreSiltEndM'], '')}, FLOAT4)
    shore_color = a.custom(material, 'ShoreColor', COLOR_HLSL,
                           {'Base': (found['TurfFieldColor'], ''), 'W': (weights, ''),
                            'Soil': (color['ShoreSoilColor'], 'RGB'), 'Silt': (color['ShoreSiltColor'], 'RGB'),
                            'Algae': (color['ShoreAlgaeColor'], 'RGB'),
                            'AlgaeAmount': (scalar['ShoreAlgaeAmount'], ''),
                            'Fine': (noise('ShoreGrainFine', 30, 22), ''), 'Broad': (noise('ShoreGrainBroad', 300, 23), ''),
                            'Grain': (scalar['ShoreGrain'], ''), 'Darken': (scalar['ShoreWetDarken'], '')}, FLOAT3)
    shore_rough = a.custom(material, 'ShoreRoughness', ROUGHNESS_HLSL,
                           {'Base': (found['TurfFieldGroundRoughness'], ''), 'W': (weights, ''),
                            'Dry': (scalar['ShoreDryRoughness'], ''), 'WetRough': (scalar['ShoreWetRoughness'], '')}, FLOAT1)
    a.output(material, shore_color, ue.MaterialProperty.MP_BASE_COLOR)
    a.output(material, found['TurfFieldGroundNormal'], ue.MaterialProperty.MP_NORMAL)
    a.output(material, shore_rough, ue.MaterialProperty.MP_ROUGHNESS)
    return material


def bake(definition, name=FIELD_NAME, folder=TEXTURES):
    """Bakes the definition's shores into the texture name (T_TrainingShoreField) in folder of the helpers' mount.
    Returns (texture, (x, y, size x, size y)) in terrain metres, or None when no water has a shore. Call inside the
    helpers of the content it belongs to (OpenGolfSavanna for Training's)."""
    a, _, _ = _assets()
    box = definition.shore_bounds()
    if not box.get_editor_property('is_valid'):
        return None
    ue = _unreal()
    low, high = box.get_editor_property('min'), box.get_editor_property('max')
    low, high, width, height = field_grid((low.x, low.y), (high.x, high.y))
    values = definition.shore_field(ue.Vector2D(*low), ue.Vector2D(*high), width, height)
    source = _project() / 'Saved/AssetImport/CourseMasks' / f'{name}.tga'
    source.parent.mkdir(parents=True, exist_ok=True)
    source.write_bytes(tga(list(values), width, height))
    texture = _import_field(a, source, name, folder)
    return texture, (low[0], low[1], high[0] - low[0], high[1] - low[1])


def configure(instance, baked):
    """Points a rough ground instance at the baked shore (bake()'s result), or at no shore when baked is None."""
    ue = _unreal()
    a, _, _ = _assets()
    MAT = ue.MaterialEditingLibrary
    texture, bounds = baked if baked else (far_texture(), (0.0, 0.0, 1.0, 1.0))
    MAT.set_material_instance_texture_parameter_value(instance, 'ShoreField', texture)
    MAT.set_material_instance_vector_parameter_value(instance, 'ShoreBoundsM', ue.LinearColor(*[float(v) for v in bounds]))
    MAT.set_material_instance_scalar_parameter_value(instance, 'ShoreRangeM', RANGE_M)
    MAT.set_material_instance_scalar_parameter_value(instance, 'ShoreLevelRangeM', LEVEL_RANGE_M)
    MAT.update_material_instance(instance)
    return a.save(instance)


def course_field_name(course):
    return f'T_{course}_ShoreField'


def configure_course(instance, definition, course):
    """Points a course's rough ground instance (course_turf.py, a child of MI_TurfRough) at the course's own shore:
    baked from its water into T_<Course>_ShoreField when a bed has a shore, else at no shore. Otherwise the instance
    would read Training's field, in Training's terrain metres. Call inside the course's helpers (course_turf.mount).
    Returns the shore's bounds, or None without one."""
    baked = bake(definition, course_field_name(course), COURSE_TEXTURES)
    configure(instance, baked)
    return baked[1] if baked else None


ROUGH_INSTANCE = '/OpenGolfSavanna/CutTurf/Materials/MI_TurfRough'

# Training's pond water: the kit's MI_GolfPond (course_water.py) tinted as the reference's murky olive-brown, its own
# instance so other maps' water keeps the kit's look. Linear RGBA, as the Water plugin's lake material takes them: blue
# absorbed most, and a strong olive scatter so the water reads turbid rather than clear.
POND_PARENT = '/OpenGolfCourse/Water/MI_GolfPond'
POND_FOLDER, POND_NAME = 'Water', 'MI_TrainingPond'
POND_PATH = f'/OpenGolfSavanna/{POND_FOLDER}/{POND_NAME}'
POND_LOOK = {'Absorption': (55.0, 60.0, 170.0, 8.0),
             'Scattering': (0.42, 0.52, 0.20, 2.0),
             'Water Albedo': (0.50, 0.58, 0.28, 0.5)}


def pond_material():
    """MI_TrainingPond, made or updated with POND_LOOK. Call inside the OpenGolfSavanna helpers."""
    ue = _unreal()
    a, _, s = _assets()
    instance = a.material_instance(POND_FOLDER, POND_NAME, s.required(POND_PARENT))
    for name, value in POND_LOOK.items():
        ue.MaterialEditingLibrary.set_material_instance_vector_parameter_value(instance, name, ue.LinearColor(*value))
    ue.MaterialEditingLibrary.update_material_instance(instance)
    return a.save(instance)


def refresh(definition):
    """After the water or its shore changes: bakes the shore and gives it to Training's rough ground. Call inside the
    OpenGolfSavanna helpers. Returns the shore's bounds, or None without one."""
    _, _, s = _assets()
    instance = s.required(ROUGH_INSTANCE)
    parameters = _unreal().MaterialEditingLibrary.get_texture_parameter_names(instance.get_base_material())
    if 'ShoreField' not in [str(name) for name in parameters]:
        # The rough material has no shore yet (ApplyTrainingShore.py --materials adds it).
        return None
    baked = bake(definition)
    configure(instance, baked)
    return baked[1] if baked else None
