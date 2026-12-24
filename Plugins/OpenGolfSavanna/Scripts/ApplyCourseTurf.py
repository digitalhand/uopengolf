# SPDX-License-Identifier: MIT
"""Make a course's own Training turf: its field, child material instances and surface presets (course_turf.py).

First bake the field outside Unreal, then run this in the editor:

    python3 Plugins/OpenGolfSavanna/Scripts/course_turf.py bake HunterRanch
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --preview-hole 1
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --remove-preview
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --blades
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --remove-blades
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --bake-blades
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course TrainingRange --look

It opens the course map, checks the field was baked from the built outlines, and writes everything under
/<Course>/Turf. The shared /OpenGolfSavanna/CutTurf assets are only read. The ground squares take the new presets
when build_course.py rebuilds the course with the site recipe's "turf" block.

--blades gives the course Training's blades (course_turf.BLADE_PRESETS) with its own blade materials, as its site
recipe's turf "blades" says (course_recipe_turf.blades), and saves the map:

- "runtime": the terrain area keeps the presets and materials, and the game places the blades by 64 m square round
  the camera, the ball and the hole while it runs (FOpenGolfTurfStreamer), so the map holds none. Any baked blades are
  taken out. build_course.py sets them itself, and a Course Designer edit needs nothing more: the blades follow the
  ground as it is.
- "baked" (the default, and a practice range's only choice): one actor per 64 m square in the map's
  Terrain/CourseTurf folder, as Training's are. Run it after the turf assets exist, and again after every full course
  rebuild, which makes a new map, or after a Course Designer edit, which rebuilds a square's ground but not its blades.

The range's 3D grass switch hides either. --remove-blades takes the baked ones out; --bake-blades bakes them whatever
the recipe says, to compare the two.

--look applies only a course's own changes to the shared look: a worn tee (course_turf.TEE_WEAR, tee_wear.py) and
fairways without mowing passes (course_turf.UNMOWN). It needs no field bake, and the map and blades stay as they are.

--preview-hole places the same blades around one hole only, as instanced actors in the map's TurfPreview folder.
--remove-preview takes them out again. A course rebuild also removes them.
"""
import argparse
import json
from pathlib import Path
import shutil
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import ApplyCourseGrass as course_grass  # noqa: E402
import BuildTerrainAssets as terrain  # noqa: E402
import course_turf as turf  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402
import savanna_assets as s  # noqa: E402
import training_shore as shore  # noqa: E402
import backups  # noqa: E402
import tee_wear as wear  # noqa: E402
import turf_field as field  # noqa: E402
import turf_shading as shading  # noqa: E402

OWNER = 'OpenGolfSavanna.ApplyCourseTurf.v1'
# Blades are placed this far round a hole's tees, aim points and cup; the rough blades fade out by 60 m.
PREVIEW_RADIUS_M = 70


def built_spec(definition):
    """The field outlines of the open course's terrain, named as build_course.py names its regions."""
    drawn = [(str(region.get_editor_property('name')), [[p.x, p.y] for p in region.get_editor_property('outline_m')])
             for region in definition.get_editor_property('regions')]
    drawn = [(turf.region_surface(name), outline) for name, outline in drawn if '|' in name]
    regions = [{'surface': turf.FIELD_SURFACES[surface], 'outline': outline} for surface, outline in drawn
               if surface in turf.FIELD_SURFACES]
    return turf.with_cuts({'default_surface': 'ROUGH', 'regions': regions}, drawn)


def open_area(course):
    map_path = turf.COURSES[course]['map']
    editor = ue.get_editor_subsystem(ue.UnrealEditorSubsystem)
    world = editor.get_editor_world()
    if not world or world.get_path_name().split('.')[0] != map_path:
        if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).load_level(map_path):
            raise RuntimeError(f'Could not open {map_path}')
    return course_grass.terrain_area(map_path)


def import_field(a, course, folder):
    source = folder / f'{turf.field_name(course)}.tga'
    if not source.is_file():
        raise RuntimeError(f'Bake the field first: python3 course_turf.py bake {course}')
    texture = a.import_asset(str(source), f'{turf.FOLDER}/Textures', turf.field_name(course))
    # As Training's field: uncompressed 8-bit channels keep the distance steps small.
    for key, value in {'srgb': False, 'compression_settings': ue.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP,
                       'mip_gen_settings': ue.TextureMipGenSettings.TMGS_SIMPLE_AVERAGE,
                       'address_x': ue.TextureAddress.TA_CLAMP, 'address_y': ue.TextureAddress.TA_CLAMP}.items():
        texture.set_editor_property(key, value)
    return a.save(texture)


def ground_instance(a, course, surface, settings, texture):
    parent = s.required(turf.SHARED + turf.GROUND[surface][1])
    instance = a.material_instance(f'{turf.FOLDER}/Materials', turf.ground_name(course, surface), parent)
    vectors, textures, scalars = turf.field_overrides(surface)
    for name, path in textures.items():
        a.MAT.set_material_instance_texture_parameter_value(instance, name, s.required(path))
    for name, value in scalars.items():
        a.MAT.set_material_instance_scalar_parameter_value(instance, name, value)
    return shading.configure_field(instance, {**settings, **vectors}, texture)


def tee_scan(a, course, name, role):
    """A prepared scan of the worn tee, imported again when PrepareTeeScans.py has written a new one; the committed
    texture when it has not run here."""
    folder, asset = f'{turf.FOLDER}/Textures', f'T_{course}_{name}{role}'
    source = PROJECT / wear.SCAN_FOLDER / f'{name}{role}.png'
    if not source.is_file():
        return s.required(f'{a.MOUNT}/{folder}/{asset}')
    return s.import_texture(str(source), folder, 'normal' if role == '_N' else 'albedo', opengl_normals=False, name=asset)


def worn_material(a, course):
    """The course's copy of the shared turf material, with the worn tee laid over its colour, normal and roughness. The
    shared material and every other course's turf stay as they are. Its turf graph is rebuilt from the shared code each
    run, so the copy follows the shared turf."""
    folder, name = f'{turf.FOLDER}/Materials', turf.worn_material_name(course)
    material = a.check_owned(a.asset_path(folder, name))
    if not material:
        material = a.TOOLS.duplicate_asset(name, f'{a.MOUNT}/{folder}', s.required(turf.SHARED + 'M_CutTurfSurface'))
        if not material:
            raise RuntimeError(f'Could not copy the shared turf material to {name}')
    color = shading.surface_color(material)
    normal = field.surface_normal(material, 'Fairway', 'TurfNormal')
    roughness = a.node(material, ue.MaterialExpressionCustom, 'SurfaceRoughness')
    kinds = ue.CustomMaterialOutputType
    float4, float3, float1 = kinds.CMOT_FLOAT4, kinds.CMOT_FLOAT3, kinds.CMOT_FLOAT1
    position = a.node(material, ue.MaterialExpressionWorldPosition, 'TurfWorldPosition'), ''

    def tone(parameter, rgb):
        return a.vector(material, parameter, (*rgb, 1), 'Tee wear'), 'RGB'
    mask = a.custom(material, 'TeeWearMask', wear.mask_hlsl(), {
        'P': position, 'O': (a.vector(material, 'FieldOriginCm', (0, 0, 0, 0), field.GROUP), 'RGBA'),
        'F': (a.vector(material, 'FieldForward', (1, 0, 0, 0), field.GROUP), 'RGBA'),
        'Box': (a.vector(material, 'WornBoxM', (0, 0, 0, 0), 'Tee wear'), 'RGBA')}, float4)
    samplers = ue.MaterialSamplerType
    mean = a.node(material, ue.MaterialExpressionConstant4Vector, 'TeeScanMean',
                  constant=ue.LinearColor(wear.SCAN_MEAN, wear.SCAN_MEAN, wear.SCAN_MEAN, .5))

    def scan(name, role, hexed=False):
        """A scan's colour and height ('_D') or normal ('_N'), hex tiled for the turf that covers most of the tee."""
        uv = a.custom(material, name + 'UV', wear.uv_hlsl(wear.SCANS[name]), {'P': position},
                      ue.CustomMaterialOutputType.CMOT_FLOAT2)
        normal_map = role == '_N'
        kind = samplers.SAMPLERTYPE_NORMAL if normal_map else samplers.SAMPLERTYPE_COLOR
        texture = tee_scan(a, course, name, role)
        if hexed:
            code = field.tiling.relief_hlsl() if normal_map else field.tiling.color_hlsl(alpha=True)
            inputs = {'UV': (uv, '')} if normal_map else {'UV': (uv, ''), 'M': (mean, '')}
            return field.hex_tiled(material, name + role, name + role, texture, kind, code, inputs,
                                   float3 if normal_map else float4), ''
        sample = a.node(material, ue.MaterialExpressionTextureSampleParameter2D, name + role, parameter_name=name + role,
                        texture=texture, sampler_type=kind, group='Tee wear',
                        sampler_source=ue.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
        a.connect(uv, sample, 'UVs')
        return sample, 'RGB' if normal_map else 'RGBA'
    scans = {'G': scan('TeeTurf', '_D', hexed=True), 'K': scan('TeeThinTurf', '_D'), 'B': scan('TeeBare', '_D')}
    blend = a.custom(material, 'TeeWearBlend', wear.BLEND_HLSL, {'M': (mask, ''), **scans}, float4), ''
    a.output(material, a.custom(material, 'TeeWearColor', wear.COLOR_HLSL, {
        'C': (color, ''), 'M': (mask, ''), 'W': blend, **scans, 'T': field._training_tone(material, 'Tee'),
        'Grass': tone('WornGrass', wear.GRASS), 'Pale': tone('WornPale', wear.PALE), 'Dark': tone('WornDark', wear.DARK),
        'Sand': tone('WornSand', wear.SAND)}, float3), ue.MaterialProperty.MP_BASE_COLOR)
    a.output(material, a.custom(material, 'TeeWearNormal', wear.normal_hlsl(), {
        'N': (normal, ''), 'W': blend, 'GN': scan('TeeTurf', '_N', hexed=True), 'BN': scan('TeeBare', '_N'),
        'G': (a.node(material, ue.MaterialExpressionVertexNormalWS, 'TurfGroundNormal'), ''),
        'D': (a.node(material, ue.MaterialExpressionPixelDepth, 'TurfReliefDepth'), ''),
        'Strength': (a.scalar(material, 'WornRelief', wear.RELIEF, 'Tee wear'), '')}, float3), ue.MaterialProperty.MP_NORMAL)
    a.output(material, a.custom(material, 'TeeWearRoughness', wear.ROUGHNESS_HLSL,
                                {'R': (roughness, ''), 'W': blend}, float1), ue.MaterialProperty.MP_ROUGHNESS)
    # Nodes of the first, computed grain (2026-12-24), now unconnected.
    field.drop_nodes(material, {'TeeWearSandUV', 'WornSandColor', 'WornSandNormal', 'Param.WornSandSizeM',
                                'Param.WornSandRelief', 'Param.WornSandMean'})
    return a.finish_material(material)


def unmow(a, course, instance):
    """The one fairway tone of a course without mowing passes; any other course's instance stays as it is."""
    changed = False
    for name, value in turf.mowing_overrides(course).items():
        now = a.MAT.get_material_instance_vector_parameter_value(instance, name)
        # Setting the tone it already has would leave the asset marked unsaved: a.save skips unchanged content.
        if max(abs(x - y) for x, y in zip((now.r, now.g, now.b, now.a), value)) > 1e-6:
            a.MAT.set_material_instance_vector_parameter_value(instance, name, ue.LinearColor(*value))
            changed = True
    if changed:
        a.MAT.update_material_instance(instance)
        a.save(instance)
    return instance


def worn_tee(a, course, settings, texture):
    """The worn tee's instance: the shared fairway turf's settings on the course's worn material. Its instance keeps the
    name every tee has, so the map and the tee's preset need no change."""
    shared = s.required(turf.SHARED + turf.GROUND['tee'][1])
    instance = a.material_instance(f'{turf.FOLDER}/Materials', turf.ground_name(course, 'tee'), worn_material(a, course))
    for kind in ('scalar', 'vector', 'texture'):
        get = getattr(a.MAT, f'get_material_instance_{kind}_parameter_value')
        put = getattr(a.MAT, f'set_material_instance_{kind}_parameter_value')
        for name in getattr(a.MAT, f'get_{kind}_parameter_names')(shared):
            put(instance, name, get(shared, name))
    for name in ('override_phys_material', 'phys_material'):
        instance.set_editor_property(name, shared.get_editor_property(name))
    values = {'WornGrass': (*wear.GRASS, 1), 'WornPale': (*wear.PALE, 1), 'WornDark': (*wear.DARK, 1), 'WornSand': (*wear.SAND, 1),
              'WornBoxM': turf.worn_tee_box(course, turf.built_layout(course)), 'TeeBoxM': turf.WHOLE_TEE_BOX,
              'WornRelief': wear.RELIEF}
    return shading.configure_field(instance, {**settings, **values}, texture)


def apply_look(course):
    """The worn tee and the unmown fairways, on the field and instances the course already has."""
    if course not in turf.TEE_WEAR | turf.UNMOWN:
        raise RuntimeError(f'{course} keeps the shared look (course_turf.TEE_WEAR, course_turf.UNMOWN)')
    mown = [turf.ground_name(course, surface) for surface in turf.GROUND] + [turf.blade_name(course, f) for f in turf.BLADES]
    area = open_area(course)
    content = PROJECT / 'Plugins' / course / 'Content'
    folder = backups.new_folder(PROJECT / 'Saved/TurfAssetBackups', 'before-course-look')
    for name in (*mown, turf.worn_material_name(course)):
        file = content / turf.FOLDER / 'Materials' / f'{name}.uasset'
        if file.is_file():
            shutil.copy2(file, folder / file.name)
    backups.finish(folder, log=ue.log)
    info = json.loads((turf.turf_folder(course) / f'{turf.field_name(course)}.json').read_text(encoding='utf-8'))
    texture = s.required(f'{turf.mount(course)}/{turf.FOLDER}/Textures/{turf.field_name(course)}')
    with s.course_helpers(turf.mount(course), content, OWNER) as a:
        if course in turf.TEE_WEAR:
            instance = worn_tee(a, course, shading.field_settings(area, info), texture)
            for material in (instance.get_editor_property('parent'), s.required(turf.SHARED + 'M_CutTurfSurface')):
                stats = a.MAT.get_statistics(material)
                ue.log(f'OPEN_GOLF_WORN_TEE_STATS {material.get_name()} pixel={stats.num_pixel_shader_instructions} '
                       f'samplers={stats.num_samplers} textures={stats.num_pixel_texture_samples}')
        for name in mown:
            unmow(a, course, s.required(f'{turf.mount(course)}/{turf.FOLDER}/Materials/{name}'))
    ue.log(f'OPEN_GOLF_COURSE_LOOK_COMPLETE {course} {len(mown)} instances backup={folder}')


def blade_instance(a, course, family, settings, texture):
    parent = s.required(turf.SHARED + turf.BLADES[family])
    instance = a.material_instance(f'{turf.FOLDER}/Materials', turf.blade_name(course, family), parent)
    return shading.configure_field(instance, {**settings, 'TeeBoxM': turf.NO_TEE_BOX}, texture)


def surface_preset(course, surface, material):
    preset = terrain.create_data(turf.preset_name(course, surface), ue.OpenGolfSurfacePreset, f'{turf.FOLDER}/Presets')
    preset.set_editor_property('surface', getattr(ue.OpenFairwaySurface, turf.GROUND[surface][2]))
    preset.set_editor_property('material', material)
    preset.set_editor_property('keep_vegetation_off', surface in turf.VEGETATION_FREE)
    return preset


def native_ground(course, definition, sand=None):
    """The ground beyond the course's surfaces, played as rough: Training's ground with the course's own rough mask.

    The rough's blades grow within 12 m of play (turf_roughs), so the ground under them is Training's rough underlay
    out to 12 m, fading to desert by 16 m (savanna_layout.ground_mask); the desert beyond carries no turf. The mask is
    traced from definition's outlines into /<Course>/Turf/Textures, with texels of at most
    savanna_layout.COURSE_MASK_TEXEL_M. sand names the desert's sand (BuildSavannaGround.SANDS, the site recipe's
    turf.native_sand); Training's red sand when None.

    A mapped rough (course_layout.shape_with_rough) has two presets of its own on the same ground: NativeRough, rough
    all through (its own instance with a white mask, so the rough ends at its outline, not at a mask texel; and the
    rough's blades fill it: bFillPlayBand), and NativeBare, the desert beside it, with no rough underlay and no blades.
    Returns the presets (ground, rough, bare).
    """
    import BuildSavannaGround as ground
    import savanna_layout
    sand = sand or ground.DEFAULT_SAND
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER) as a:
        mask, minimum, maximum = ground.course_mask(definition, f'{turf.FOLDER}/Textures', f'T_{course}_RoughMask',
                                                    savanna_layout.COURSE_MASK_TEXEL_M)
        parent = s.required('/OpenGolfSavanna/Ground/Materials/M_SavannaGround')
        material = a.material_instance(f'{turf.FOLDER}/Materials', f'MI_{course}_NativeGround', parent)
        ground.configure_ground(material, 0.0, mask, minimum, maximum, sand)
        a.save(material)
        rough = a.material_instance(f'{turf.FOLDER}/Materials', f'MI_{course}_NativeRough', parent)
        ground.configure_ground(rough, 0.0, s.required(s.WHITE_MASK), minimum, maximum, sand)
        a.save(rough)
        bare = a.material_instance(f'{turf.FOLDER}/Materials', f'MI_{course}_NativeBare', parent)
        ground.configure_ground(bare, 1.0, mask, minimum, maximum, sand)
        a.save(bare)

        def preset(name, instance, fill=False, bare_ground=False):
            result = terrain.create_data(f'DA_{course}_{name}', ue.OpenGolfSurfacePreset, f'{turf.FOLDER}/Presets')
            result.set_editor_property('surface', ue.OpenFairwaySurface.ROUGH)
            result.set_editor_property('material', instance)
            result.set_editor_property('keep_vegetation_off', bare_ground)
            result.set_editor_property('fill_play_band', fill)
            return a.save(result)
        return (preset('NativeGround', material), preset('NativeRough', rough, fill=True),
                preset('NativeBare', bare, bare_ground=True))


def apply(course, area=None, verify_outlines=True):
    folder = turf.turf_folder(course)
    area = area or open_area(course)
    baked = json.loads((folder / 'course-field.json').read_text(encoding="utf-8"))
    if verify_outlines and not turf.same_spec(built_spec(area.definition), baked):
        raise RuntimeError(f'The built outlines differ from the baked field: bake it again (course_turf.py bake {course})')
    info = json.loads((folder / f'{turf.field_name(course)}.json').read_text(encoding="utf-8"))
    settings = shading.field_settings(area, info)
    made = []
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER) as a:
        texture = import_field(a, course, folder)
        for surface in turf.GROUND:
            if surface == 'tee' and course in turf.TEE_WEAR:
                material = worn_tee(a, course, settings, texture)
            else:
                material = ground_instance(a, course, surface, settings, texture)
            unmow(a, course, material)
            if surface == 'rough':
                # The course's own shore (training_shore.py): never Training's field, which its parent holds.
                shore.configure_course(material, area.definition, course)
            made += [material.get_path_name(), a.save(surface_preset(course, surface, material)).get_path_name()]
        for family in turf.BLADES:
            made.append(unmow(a, course, blade_instance(a, course, family, settings, texture)).get_path_name())
    ue.log(f'OPEN_GOLF_COURSE_TURF_APPLIED {course} {len(made) + 1} assets: {texture.get_path_name()} ' + ' '.join(made))
    return made


def hole_path(course, number):
    """A hole's tees, aim points and cup in terrain metres, as the course was built."""
    hole = next((h for h in turf.built_layout(course)['holes'] if h['number'] == number), None)
    if not hole:
        raise RuntimeError(f'{course} has no hole {number}')
    points = [*hole['tees_m'].values(), *hole['routing_m'], hole['cup_m']]
    return [ue.Vector2D(*unreal_xy(p)) for p in points]


def _save_map():
    if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
        raise RuntimeError('Could not save the map')


def blade_inputs(course):
    """The course's blade presets (course_turf.BLADE_PRESETS) and the swap of each shared blade material for its own."""
    presets = [s.required(turf.PRESETS + name) for name in turf.BLADE_PRESETS]
    materials = f'{turf.mount(course)}/{turf.FOLDER}/Materials/'
    remap = {s.required(turf.SHARED + shared): s.required(materials + own) for shared, own in turf.blade_remap(course).items()}
    return presets, remap


def blade_mode(course):
    """How the course's blades are made, from its committed site recipe: "baked" or "runtime"."""
    return turf.blade_mode(turf.recipe(course))


def set_runtime_blades(course, area):
    """The course's blade presets and materials on its terrain area, for the game to place the blades round play
    (AOpenGolfTerrainArea::TurfPresets). The map references them, so they cook with it."""
    presets, remap = blade_inputs(course)
    area.set_editor_property('turf_presets', presets)
    area.set_editor_property('turf_materials', remap)


def runtime_blades(course):
    """The blades placed while playing: the area takes the presets, and baked blades come out. Saves the map."""
    area = open_area(course)
    set_runtime_blades(course, area)
    removed = ue.OpenGolfTerrainBuilder.remove_course_turf(area)
    _save_map()
    ue.log(f'OPEN_GOLF_COURSE_TURF_RUNTIME {course}: {len(area.turf_presets)} presets, {removed} baked actors removed')
    return removed


def place_blades(course):
    """The course's blades as its recipe says; a sentence for a report."""
    if blade_mode(course) == 'runtime':
        removed = runtime_blades(course)
        return f'Blades placed while playing; {removed} baked actors removed (map saved).'
    count, actors = blades(course)
    return f'Blades baked again: {count} instances in {actors} actors (map saved).'


def preview(course, number):
    """Training's blades round one hole, with the course's blade materials, saved in the map's TurfPreview folder."""
    area = open_area(course)
    presets, remap = blade_inputs(course)
    result = ue.OpenGolfTerrainBuilder.place_turf_preview(area, presets, remap, hole_path(course, number),
                                                          PREVIEW_RADIUS_M, f'TurfPreview/Hole_{number:02d}')
    # Unreal Python returns the out values, or None when the function returns false.
    if not result:
        raise RuntimeError('Turf preview failed; see the log')
    count, error = result
    _save_map()
    ue.log(f'OPEN_GOLF_TURF_PREVIEW {course} hole {number}: {count} instances')
    return count


def remove_preview(course):
    removed = ue.OpenGolfTerrainBuilder.remove_turf_preview(open_area(course))
    _save_map()
    ue.log(f'OPEN_GOLF_TURF_PREVIEW_REMOVED {course}: {removed} actors')
    return removed


def blades(course):
    """Training's blades over the whole course, baked into the map as Training's are, one actor per 64 m square. A
    practice range's grow on its own surfaces only (course_turf.blade_regions)."""
    area = open_area(course)
    presets, remap = blade_inputs(course)
    own = turf.blade_regions(turf.built_layout(course))
    # Never both: the game would place a second layer over the baked one.
    area.set_editor_property('turf_presets', [])
    area.set_editor_property('turf_materials', {})
    definition = area.definition
    every = list(definition.get_editor_property('regions'))
    try:
        # The placement reads the terrain's regions, so for its run the terrain holds only the range's own.
        if own is not None:
            definition.set_editor_property('regions', [r for r in every if str(r.get_editor_property('name')) in own])
        result = ue.OpenGolfTerrainBuilder.place_course_turf(area, presets, remap, turf.BLADES_FOLDER)
    finally:
        if own is not None:
            definition.set_editor_property('regions', every)
    # Unreal Python returns the out values, or None when the function returns false.
    if not result:
        raise RuntimeError(f'Course turf failed and the previous blades were kept: {result}')
    count, actors, _ = result
    _save_map()
    ue.log(f'OPEN_GOLF_COURSE_TURF_BLADES {course}: {count} instances in {actors} actors')
    return count, actors


def remove_blades(course):
    removed = ue.OpenGolfTerrainBuilder.remove_course_turf(open_area(course))
    _save_map()
    ue.log(f'OPEN_GOLF_COURSE_TURF_BLADES_REMOVED {course}: {removed} actors')
    return removed


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--course', required=True, choices=sorted(turf.COURSES))
    action = parser.add_mutually_exclusive_group()
    action.add_argument('--preview-hole', type=int)
    action.add_argument('--remove-preview', action='store_true')
    action.add_argument('--blades', action='store_true')
    action.add_argument('--bake-blades', action='store_true')
    action.add_argument('--remove-blades', action='store_true')
    action.add_argument('--look', action='store_true')
    args = parser.parse_args()
    if args.preview_hole:
        preview(args.course, args.preview_hole)
    elif args.remove_preview:
        remove_preview(args.course)
    elif args.blades:
        ue.log(place_blades(args.course))
    elif args.bake_blades:
        blades(args.course)
    elif args.remove_blades:
        remove_blades(args.course)
    elif args.look:
        apply_look(args.course)
    else:
        apply(args.course)
