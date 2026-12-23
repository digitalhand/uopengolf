# SPDX-License-Identifier: MIT
"""Build the open-licence desert ground parent, /OpenGolfSavanna/Ground/Materials/M_SavannaGround.

    py "<project>/Plugins/OpenGolfSavanna/Scripts/BuildSavannaGround.py"
    py "<project>/Plugins/OpenGolfSavanna/Scripts/BuildSavannaGround.py" --import-sand Ground079L

Fetch the sources first:
    python3 Plugins/OpenGolfSavanna/Scripts/FetchPolyHaven.py red_sand leafy_grass
    python3 Plugins/OpenGolfSavanna/Scripts/FetchAmbientCG.py Rock029 Ground079L

The ground is a sand base with Rock029 patches (ambientCG, CC0), and near play the rough
underlay (Poly Haven leafy_grass, CC0) through a per-course mask texture. Each texture is
scaled so its mean lands on a target colour, so a sand can be swapped without retuning the
rest. Instances choose the sand (SANDS) and set the course mask and its bounds;
NativeOnly=1 drops the rough for ground outside the course. Parameter names match the
earlier ground material, so instances can be reparented in place.

--import-sand imports one sand's textures only, for a course that picks it (the site recipe's turf.native_sand),
without rebuilding the shared parent.
"""
from pathlib import Path
import importlib
import sys

import unreal as ue

PROJECT = Path(ue.Paths.project_dir()).resolve()
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
sys.path.insert(0, str(HERE))
import art_root
import asset_naming as names
import BuildTerrainAssets as terrain
import savanna_assets as s

s = importlib.reload(s)
terrain = importlib.reload(terrain)
a = s.a
PARENT = 'M_SavannaGround'
POLYHAVEN = art_root.art_root() / 'PolyHaven'
ROCK_SOURCE = PROJECT / 'Saved/AssetImport/Rock029'
# Sands: textures and the mean sRGB colour of each JPG colour map (averaged in linear space).
# red_sand was chosen over aerial_sand on 2026-10-21; aerial_sand's dune bumps repeated every
# 2.5 m. red_sand's detail is mostly in its normal map. A sand may set its own target colour,
# and colours and scalars of the parent that suit it (the rock patches, its tiling).
SANDS = {
    'red_sand': dict(folder='RedSand', mean='815A46'),
    # Club Campestre's pale gravelly desert: ambientCG Ground079L at 4K (FetchAmbientCG.py). It keeps its own colour
    # and tiles every 3 m (its largest pebbles are 2-3 cm). Its own stones carry the detail, so the Rock029 patches
    # are fewer and tinted to them rather than to red_sand's red rock.
    'Ground079L': dict(folder='Ground079L', mean='B79B75', target='B79B75', ambientcg=True,
                       scalars={'SandSizeCm': 300.0, 'SandNormalStrength': 0.45, 'RockAmount': 0.15},
                       colors={'RockTarget': '8C7860'}),
}
ROCK_MEAN = '7D5538'
LEAFY_GRASS = '/OpenGolfSavanna/Ground/Textures/LeafyGrass/'
# Target colours for the rendered desert in the close view.
SAND_TARGET = '835D45'
ROCK_TARGET = '87583C'
LUMA = 'float3(0.2126,0.7152,0.0722)'


def import_sand(name):
    folder = f"Ground/Textures/{SANDS[name]['folder']}"
    if SANDS[name].get('ambientcg'):
        return import_ambientcg_sand(name, folder)
    maps = POLYHAVEN / name / 'maps'
    if not (maps / f'{name}_diff_2k.jpg').exists():
        raise RuntimeError(f'Run FetchPolyHaven.py {name} first: {maps} has no maps')
    normal = s.import_texture(str(maps / f'{name}_nor_gl_2k.jpg'), folder, 'normal')
    return {'SandColor': s.import_texture(str(maps / f'{name}_diff_2k.jpg'), folder, 'albedo'),
            'SandNormal': normal,
            'SandRoughness': s.import_texture(str(maps / f'{name}_rough_2k.jpg'), folder, 'roughness', normal)}


def import_ambientcg_sand(name, folder):
    """An ambientCG sand's colour and DirectX normal at the resolution it was fetched at. Its roughness keeps the
    usual 1K cap: the parent's roughness floor (0.9) hides finer detail."""
    import FetchAmbientCG as fetch
    source = PROJECT / 'Saved/AssetImport' / name
    path = lambda role: str(source / fetch.map_name(name, role))
    if not Path(path('Color')).exists():
        raise RuntimeError(f'Run FetchAmbientCG.py {name} first: {source} has no maps')
    size = int(fetch.resolution(name).rstrip('K')) * 1024
    normal = s.import_texture(path('NormalDX'), folder, 'normal', opengl_normals=False,
                              name=names.texture(name, 'NormalDX'), max_size=size)
    return {'SandColor': s.import_texture(path('Color'), folder, 'albedo', name=names.texture(name, 'Color'),
                                          max_size=size),
            'SandNormal': normal,
            'SandRoughness': s.import_texture(path('Roughness'), folder, 'roughness', normal,
                                              name=names.texture(name, 'Roughness'))}


def import_sands(sands):
    """Import the named sands' textures only; the shared parent is left as it is."""
    with s.savanna_helpers():
        imported = {name: import_sand(name) for name in sands}
    for name, textures in imported.items():
        sizes = ' '.join(f"{k}={t.get_path_name()}@{t.get_editor_property('max_texture_size')}" for k, t in textures.items())
        ue.log(f'OPEN_GOLF_SAVANNA_SAND_IMPORTED {name} {sizes}')
    return imported


def import_rock():
    if not (ROCK_SOURCE / 'Rock029_2K-JPG_Color.jpg').exists():
        raise RuntimeError(f'Run FetchAmbientCG.py Rock029 first: {ROCK_SOURCE} has no maps')
    folder = 'Ground/Textures/Rock029'
    return {'RockColor': s.import_texture(str(ROCK_SOURCE / 'Rock029_2K-JPG_Color.jpg'), folder, 'albedo'),
            'RockNormal': s.import_texture(str(ROCK_SOURCE / 'Rock029_2K-JPG_NormalDX.jpg'), folder, 'normal',
                                           opengl_normals=False)}


def sample(material, name, texture, uv, kind):
    node = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, name, parameter_name=name,
                  texture=texture, sampler_type=kind)
    a.connect(uv, node, 'UVs')
    return node


def tiling(material, name, position, size_name, size_cm):
    size = a.scalar(material, size_name, size_cm, 'Ground')
    return a.custom(material, name, 'return P.xy/max(S,1.0);', {'P': (position, ''), 'S': (size, '')},
                    ue.CustomMaterialOutputType.CMOT_FLOAT2)


def build_parent(sand, rock):
    material = a.material('Ground/Materials', PARENT)
    # Course ground tiles are Nanite meshes: without the saved flag a cooked game draws them with the default material.
    material.set_editor_property('used_with_nanite', True)
    COLOR, NORMAL = ue.MaterialSamplerType.SAMPLERTYPE_COLOR, ue.MaterialSamplerType.SAMPLERTYPE_NORMAL
    MASKS = ue.MaterialSamplerType.SAMPLERTYPE_MASKS
    world = a.node(material, ue.MaterialExpressionWorldPosition, 'WorldPosition')
    meters = a.node(material, ue.MaterialExpressionTextureCoordinate, 'TerrainMeters')
    depth = a.node(material, ue.MaterialExpressionPixelDepth, 'GroundDepth')
    sand_uv = tiling(material, 'SandUV', world, 'SandSizeCm', 250.0)
    rock_uv = tiling(material, 'RockUV', world, 'RockSizeCm', 600.0)
    grass_uv = tiling(material, 'GrassUV', world, 'GrassSizeCm', 180.0)
    # The course mask covers the terrain's detail bounds: (minimum x, minimum y, size x, size y) in metres.
    bounds = a.vector(material, 'MaskBounds', (0.0, 0.0, 1.0, 1.0), 'Course')
    mask_uv = a.custom(material, 'CourseMaskUV', 'return (M.xy-B.xy)/max(B.zw,0.001);',
                       {'M': (meters, ''), 'B': (bounds, 'RGBA')}, ue.CustomMaterialOutputType.CMOT_FLOAT2)
    mask = sample(material, 'CourseMask', s.required(s.WHITE_MASK), mask_uv, MASKS)
    native = a.scalar(material, 'NativeOnly', 0, 'Course')
    rough_weight = a.custom(material, 'RoughWeight', 'return M*(1-N);', {'M': (mask, 'R'), 'N': (native, '')},
                            ue.CustomMaterialOutputType.CMOT_FLOAT1)
    sand_color = sample(material, 'SandColor', sand['SandColor'], sand_uv, COLOR)
    sand_normal = sample(material, 'SandNormal', sand['SandNormal'], sand_uv, NORMAL)
    sand_rough = sample(material, 'SandRoughness', sand['SandRoughness'], sand_uv, MASKS)
    rock_color = sample(material, 'RockColor', rock['RockColor'], rock_uv, COLOR)
    rock_normal = sample(material, 'RockNormal', rock['RockNormal'], rock_uv, NORMAL)
    grass_color = sample(material, 'GrassColor', s.required(LEAFY_GRASS + names.source_texture('leafy_grass_diff')), grass_uv, COLOR)
    grass_normal = sample(material, 'GrassNormal', s.required(LEAFY_GRASS + names.source_texture('leafy_grass_nor_gl')), grass_uv, NORMAL)

    # Rock patches: two octaves of seam-free value noise, thresholded, and never in the rough.
    large = a.custom(material, 'RockNoiseLarge', terrain.value_noise(3100, seed=1), {'P': (world, '')},
                     ue.CustomMaterialOutputType.CMOT_FLOAT1)
    small = a.custom(material, 'RockNoiseSmall', terrain.value_noise(1100, seed=2), {'P': (world, '')},
                     ue.CustomMaterialOutputType.CMOT_FLOAT1)
    rock_weight = a.custom(material, 'RockWeight',
                           'float n=0.65*A+0.35*B; return saturate((n-(1-Amount))/max(Edge,0.001))*(1-W);',
                           {'A': (large, ''), 'B': (small, ''), 'W': (rough_weight, ''),
                            'Amount': (a.scalar(material, 'RockAmount', 0.3, 'Rock'), ''),
                            'Edge': (a.scalar(material, 'RockEdge', 0.08, 'Rock'), '')},
                           ue.CustomMaterialOutputType.CMOT_FLOAT1)
    color = a.custom(material, 'GroundColor',
                     'float macro=0.5+0.5*sin(P.x/2300.0)*sin(P.y/1700.0);\n'
                     'float3 sand=S*ST/max(SM,0.001);\n'
                     'float3 stone=R*RT/max(RM,0.001);\n'
                     'float3 dry=lerp(sand,stone,Rock)*(0.92+macro*0.16);\n'
                     f'float3 turf=lerp(L,H,saturate(0.25+dot(G,{LUMA})*0.65+macro*0.15));\n'
                     'return lerp(dry,turf,W);',
                     {'P': (world, ''), 'S': (sand_color, 'RGB'), 'R': (rock_color, 'RGB'), 'G': (grass_color, 'RGB'),
                      'ST': (a.vector(material, 'SandTarget', a.linear_color(SAND_TARGET), 'Sand'), 'RGB'),
                      'SM': (a.vector(material, 'SandMean', a.linear_color(SANDS['red_sand']['mean']), 'Sand'), 'RGB'),
                      'RT': (a.vector(material, 'RockTarget', a.linear_color(ROCK_TARGET), 'Rock'), 'RGB'),
                      'RM': (a.vector(material, 'RockMean', a.linear_color(ROCK_MEAN), 'Rock'), 'RGB'),
                      'L': (a.vector(material, 'RoughLow', a.linear_color('53653B'), 'Rough'), 'RGB'),
                      'H': (a.vector(material, 'RoughHigh', a.linear_color('7B8952'), 'Rough'), 'RGB'),
                      'Rock': (rock_weight, ''), 'W': (rough_weight, '')},
                     ue.CustomMaterialOutputType.CMOT_FLOAT3)
    # Normal detail fades out with distance, so the open desert stays stable in motion.
    normal = a.custom(material, 'GroundNormal',
                      'float fade=1-smoothstep(2000.0,8000.0,D);\n'
                      'float3 up=float3(0,0,1);\n'
                      'float3 dry=lerp(lerp(up,SN,SS*fade),lerp(up,RN,RS*fade),Rock);\n'
                      'return normalize(lerp(dry,lerp(up,GN,GS*fade),W));',
                      {'D': (depth, ''), 'SN': (sand_normal, 'RGB'), 'RN': (rock_normal, 'RGB'), 'GN': (grass_normal, 'RGB'),
                       'SS': (a.scalar(material, 'SandNormalStrength', 0.3, 'Sand'), ''),
                       'RS': (a.scalar(material, 'RockNormalStrength', 0.5, 'Rock'), ''),
                       'GS': (a.scalar(material, 'GrassNormalStrength', 0.15, 'Rough'), ''),
                       'Rock': (rock_weight, ''), 'W': (rough_weight, '')},
                      ue.CustomMaterialOutputType.CMOT_FLOAT3)
    roughness = a.custom(material, 'GroundRoughness', 'return max(F,lerp(SR,0.9,saturate(Rock+W)));',
                         {'F': (a.scalar(material, 'Roughness', 0.9, 'Ground'), ''), 'SR': (sand_rough, 'G'),
                          'Rock': (rock_weight, ''), 'W': (rough_weight, '')},
                         ue.CustomMaterialOutputType.CMOT_FLOAT1)
    a.output(material, color, ue.MaterialProperty.MP_BASE_COLOR)
    a.output(material, normal, ue.MaterialProperty.MP_NORMAL)
    a.output(material, roughness, ue.MaterialProperty.MP_ROUGHNESS)
    a.output(material, a.scalar(material, 'Specular', 0.08, 'Ground'), ue.MaterialProperty.MP_SPECULAR)
    return a.finish_material(material)


def build():
    with s.savanna_helpers():
        sands = {name: import_sand(name) for name in SANDS}
        rock = import_rock()
        parent = build_parent(sands['red_sand'], rock)
    ue.log(f'OPEN_GOLF_SAVANNA_GROUND_COMPLETE {parent.get_path_name()} sands={sorted(sands)}')
    return parent, sands


# Ground under the Grass Medium tiles: Leafy Grass tinted to the shaded base of the blades (their
# albedo averages 60632A), so gaps between tiles and the cull fade read as grass. Linear colours,
# about half the blades' albedo: 3D blades render darker than flat ground under the same light.
ROUGH_UNDERLAY_COLORS = {"RoughLow": (0.012, 0.024, 0.005, 1.0), "RoughHigh": (0.035, 0.06, 0.015, 1.0)}
DEFAULT_SAND = 'red_sand'


MASK_SIZE = (1024, 512)
TGA_HEADER = 18


def play_outlines(definition):
    """The outlines a course's rough mask follows: every region that is not rough, and the water the turf surrounds
    (a natural bank, as UOpenGolfTerrainDefinition::DistanceFromPlay), in terrain metres."""
    regions = [[(p.x, p.y) for p in region.outline_m] for region in definition.regions
               if region.surface and region.surface.surface != ue.OpenFairwaySurface.ROUGH]
    return regions + [[(p.x, p.y) for p in bed.outline_m] for bed in definition.water_beds
                      if bed.natural_bank and len(bed.outline_m) >= 3]


def rough_fills(definition):
    """The outlines of a course's mapped rough, which is rough all through: the regions build_course.py names
    "rough|<map id>", in terrain metres."""
    return [[(p.x, p.y) for p in region.outline_m] for region in definition.regions
            if str(region.name).startswith('rough|') and len(region.outline_m) >= 3]


def mask_source(name):
    """The grey TGA a course mask is imported from."""
    return PROJECT / 'Saved/AssetImport/CourseMasks' / f'{name}.tga'


def mask_values(name):
    """A course mask's texels from its source, one byte each, row zero at the minimum Y, with its width and height."""
    data = mask_source(name).read_bytes()
    width, height = int.from_bytes(data[12:14], 'little'), int.from_bytes(data[14:16], 'little')
    texels = data[TGA_HEADER::3]
    if not texels or len(texels) != width * height:
        raise RuntimeError(f'{mask_source(name)} is not a course mask')
    return texels, width, height


def course_mask(definition, folder, name, texel_m=None):
    """Write and import a course's rough mask (white near play and all through its mapped rough) into folder/name of
    the current helpers: MASK_SIZE, or with texel_m the power-of-two size whose texels span at most that
    (savanna_layout.mask_size).

    Returns the texture and the definition's detail bounds, which the mask covers.
    """
    import savanna_layout
    import struct
    savanna_layout = importlib.reload(savanna_layout)
    minimum = definition.get_editor_property('detail_minimum_m')
    maximum = definition.get_editor_property('detail_maximum_m')
    outlines = play_outlines(definition)
    width, height = (savanna_layout.mask_size((minimum.x, minimum.y), (maximum.x, maximum.y), texel_m) if texel_m
                     else MASK_SIZE)
    values = savanna_layout.ground_mask(outlines, (minimum.x, minimum.y), (maximum.x, maximum.y), width, height,
                                        rough_fills(definition))
    source = mask_source(name)
    source.parent.mkdir(parents=True, exist_ok=True)
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, width, height, 24, 0x20)
    source.write_bytes(header + b''.join(bytes((v, v, v)) for v in values))
    texture = a.import_asset(str(source), folder, name)
    texture.set_editor_property('srgb', False)
    texture.set_editor_property('compression_settings', ue.TextureCompressionSettings.TC_MASKS)
    texture.set_editor_property('mip_gen_settings', ue.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE)
    texture.set_editor_property('address_x', ue.TextureAddress.TA_CLAMP)
    texture.set_editor_property('address_y', ue.TextureAddress.TA_CLAMP)
    return a.save(texture), minimum, maximum


def check_mask_bounds(definition, path):
    """Every material instance sampling the rough mask at path must map it over the definition's detail bounds, which a
    re-baked mask covers; otherwise the new mask would land in the wrong place. Changes nothing."""
    library = ue.EditorAssetLibrary
    minimum = definition.get_editor_property('detail_minimum_m')
    maximum = definition.get_editor_property('detail_maximum_m')
    expected = (minimum.x, minimum.y, maximum.x - minimum.x, maximum.y - minimum.y)
    wrong = []
    for package in library.find_package_referencers_for_asset(path, load_assets_to_confirm=True):
        instance = library.load_asset(str(package))
        if not isinstance(instance, ue.MaterialInstanceConstant):
            continue
        bounds = ue.MaterialEditingLibrary.get_material_instance_vector_parameter_value(instance, 'MaskBounds')
        if any(abs(have - want) > 0.01 for have, want in zip((bounds.r, bounds.g, bounds.b, bounds.a), expected)):
            wrong.append(f'{instance.get_path_name()} {bounds.r},{bounds.g},{bounds.b},{bounds.a}')
    if wrong:
        raise RuntimeError(f"Mask bounds differ from the detail bounds {expected}; nothing was changed: {'; '.join(wrong)}")


def refresh_course_mask(definition):
    """Re-bake, in place, the rough mask the terrain's default ground samples, from the definition's current outlines,
    then check that every play outline is solid rough. The instances keep their bounds. Ground without a mask of its own
    (the shared white one) is left alone. Returns the number of outline points checked."""
    import savanna_layout
    material = definition.default_surface.material
    mask = (ue.MaterialEditingLibrary.get_material_instance_texture_parameter_value(material, 'CourseMask')
            if isinstance(material, ue.MaterialInstanceConstant) else None)
    path = mask.get_path_name().split('.')[0] if mask else s.WHITE_MASK
    if path == s.WHITE_MASK:
        return 0
    check_mask_bounds(definition, path)
    mount, _, relative = path.strip('/').partition('/')
    folder, name = relative.rsplit('/', 1)
    content = PROJECT / 'Content' if mount == 'Game' else PROJECT / 'Plugins' / mount / 'Content'
    # The mask keeps the generator that owns it.
    with s.course_helpers('/' + mount, content, ue.EditorAssetLibrary.get_metadata_tag(mask, 'Generator')) as helpers:
        # Refuse before course_mask overwrites the source, so a refused import leaves source and texture matching.
        helpers.check_owned(path)
        _, minimum, maximum = course_mask(definition, folder, name, savanna_layout.COURSE_MASK_TEXEL_M)
    outlines = play_outlines(definition)
    texels, width, height = mask_values(name)
    uncovered = savanna_layout.mask_shortfall(texels, outlines, (minimum.x, minimum.y), (maximum.x, maximum.y), width, height)
    if uncovered:
        raise RuntimeError(f'The rebuilt rough mask leaves {len(uncovered)} play outline points uncovered, '
                           f'first at {uncovered[0]}')
    return sum(len(outline) for outline in outlines)


def apply_rough_underlay(instance):
    """Point a ground instance's rough at Leafy Grass with the underlay colours."""
    MAT = ue.MaterialEditingLibrary
    MAT.set_material_instance_texture_parameter_value(instance, 'GrassColor', s.required(LEAFY_GRASS + names.source_texture('leafy_grass_diff')))
    MAT.set_material_instance_texture_parameter_value(instance, 'GrassNormal', s.required(LEAFY_GRASS + names.source_texture('leafy_grass_nor_gl')))
    for name, rgba in ROUGH_UNDERLAY_COLORS.items():
        MAT.set_material_instance_vector_parameter_value(instance, name, ue.LinearColor(*rgba))
    MAT.update_material_instance(instance)
    return instance


def configure_ground(instance, native, mask, minimum, maximum, sand=DEFAULT_SAND):
    """Point a ground instance at M_SavannaGround with a course's mask and bounds.

    Every earlier override is cleared first, so references to an earlier parent's textures don't survive.
    """
    MAT = ue.MaterialEditingLibrary
    MAT.set_material_instance_parent(instance, s.required(f'/OpenGolfSavanna/Ground/Materials/{PARENT}'))
    MAT.clear_all_material_instance_parameters(instance)
    textures, colors, scalars = sand_settings(sand)
    for name, path in textures.items():
        MAT.set_material_instance_texture_parameter_value(instance, name, s.required(path))
    for name, color in colors.items():
        MAT.set_material_instance_vector_parameter_value(instance, name, ue.LinearColor(*a.linear_color(color)))
    for name, value in scalars.items():
        MAT.set_material_instance_scalar_parameter_value(instance, name, value)
    MAT.set_material_instance_texture_parameter_value(instance, 'CourseMask', mask)
    bounds = ue.LinearColor(minimum.x, minimum.y, maximum.x - minimum.x, maximum.y - minimum.y)
    MAT.set_material_instance_vector_parameter_value(instance, 'MaskBounds', bounds)
    MAT.set_material_instance_scalar_parameter_value(instance, 'NativeOnly', native)
    if not native:
        apply_rough_underlay(instance)
    MAT.update_material_instance(instance)
    return instance


def sand_settings(name):
    """Texture, colour and scalar overrides that select a sand on an instance of the parent."""
    if name not in SANDS:
        raise RuntimeError(f'Unknown sand {name!r}; choose from {sorted(SANDS)}')
    sand = SANDS[name]
    folder = f"/OpenGolfSavanna/Ground/Textures/{sand['folder']}/"
    if sand.get('ambientcg'):
        roles = (('SandColor', 'Color'), ('SandNormal', 'NormalDX'), ('SandRoughness', 'Roughness'))
        textures = {parameter: folder + names.texture(name, role) for parameter, role in roles}
    else:
        roles = (('SandColor', 'diff'), ('SandNormal', 'nor_gl'), ('SandRoughness', 'rough'))
        textures = {parameter: folder + names.source_texture(f'{name}_{role}') for parameter, role in roles}
    colors = {'SandMean': sand['mean'], 'SandTarget': sand.get('target', SAND_TARGET), **sand.get('colors', {})}
    return textures, colors, dict(sand.get('scalars', {}))


if __name__ == '__main__':
    import argparse
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--import-sand', nargs='+', choices=sorted(SANDS), metavar='SAND',
                        help='Import these sands\' textures only')
    args, _ = parser.parse_known_args()
    if args.import_sand:
        import_sands(args.import_sand)
    else:
        build()
