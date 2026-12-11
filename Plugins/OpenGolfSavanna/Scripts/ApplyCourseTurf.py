# SPDX-License-Identifier: MIT
"""Make a course's own Training turf: its field, child material instances and surface presets (course_turf.py).

First bake the field outside Unreal, then run this in the editor:

    python3 Plugins/OpenGolfSavanna/Scripts/course_turf.py bake HunterRanch
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --preview-hole 1
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --remove-preview
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --blades
    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyCourseTurf.py" --course HunterRanch --remove-blades

It opens the course map, checks the field was baked from the built outlines, and writes everything under
/<Course>/Turf. The shared /OpenGolfSavanna/CutTurf assets are only read. The ground squares take the new presets
when build_course.py rebuilds the course with the site recipe's "turf" block.

--blades bakes Training's blades (course_turf.BLADE_PRESETS) over the whole course with the course's own blade
materials, one actor per 64 m square in the map's Terrain/CourseTurf folder, and saves the map. The range's 3D grass
switch hides them. Run it after the turf assets exist, and again after every full course rebuild, which makes a new
map, or after a Course Designer edit, which rebuilds a square's ground but not its blades. --remove-blades takes them
out.

--preview-hole places the same blades around one hole only, as instanced actors in the map's TurfPreview folder.
--remove-preview takes them out again. A course rebuild also removes them.

--hold-green keeps the course's greens as they were while the mixed-tone green is reviewed on Training: the course's own
instances override the green mottle's amounts with 0 (course_turf.GREEN_MOTTLE_HELD; a normal run re-applies it).
--release-green removes exactly those overrides, so the course takes the shared green. Neither opens the map.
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
import ApplyCourseGrass as course_grass  # noqa: E402
import BuildTerrainAssets as terrain  # noqa: E402
import course_turf as turf  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402
import savanna_assets as s  # noqa: E402
import turf_shading as shading  # noqa: E402

OWNER = 'OpenGolfSavanna.ApplyCourseTurf.v1'
# Blades are placed this far round a hole's tees, aim points and cup; the rough blades fade out by 60 m.
PREVIEW_RADIUS_M = 70


def built_spec(definition):
    """The field outlines of the open course's terrain, named as build_course.py names its regions."""
    regions = []
    for region in definition.get_editor_property('regions'):
        surface = turf.region_surface(str(region.get_editor_property('name')))
        if surface in turf.FIELD_SURFACES:
            regions.append({'surface': turf.FIELD_SURFACES[surface],
                            'outline': [[p.x, p.y] for p in region.get_editor_property('outline_m')]})
    return {'default_surface': 'ROUGH', 'regions': regions}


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


def apply(course):
    folder = turf.turf_folder(course)
    area = open_area(course)
    baked = json.loads((folder / 'course-field.json').read_text())
    if not turf.same_spec(built_spec(area.definition), baked):
        raise RuntimeError(f'The built outlines differ from the baked field: bake it again (course_turf.py bake {course})')
    info = json.loads((folder / f'{turf.field_name(course)}.json').read_text())
    settings = shading.field_settings(area, info)
    made = []
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER) as a:
        texture = import_field(a, course, folder)
        for surface in turf.GROUND:
            material = ground_instance(a, course, surface, settings, texture)
            made += [material.get_path_name(), a.save(surface_preset(course, surface, material)).get_path_name()]
        for family in turf.BLADES:
            made.append(blade_instance(a, course, family, settings, texture).get_path_name())
        if course in turf.GREEN_MOTTLE_HELD:
            _hold_green(a, course)
    ue.log(f'OPEN_GOLF_COURSE_TURF_APPLIED {course} {len(made) + 1} assets: {texture.get_path_name()} ' + ' '.join(made))
    return made


def hole_path(course, number):
    """A hole's tees, aim points and cup in terrain metres, as the course was built."""
    hole = next((h for h in turf.built_layout(course)['holes'] if h['number'] == number), None)
    if not hole:
        raise RuntimeError(f'{course} has no hole {number}')
    points = [*hole['tees_m'].values(), *hole['routing_m'], hole['cup_m']]
    return [ue.Vector2D(*unreal_xy(p)) for p in points]


def _own_instances(course):
    folder = f'{turf.mount(course)}/{turf.FOLDER}/Materials/'
    return [(name, s.required(folder + name)) for name in turf.instance_names(course)]


def _hold_green(a, course):
    held = turf.green_mottle_held_parameters()
    for _, instance in _own_instances(course):
        for parameter in held:
            a.MAT.set_material_instance_scalar_parameter_value(instance, parameter, 0.0)
        a.MAT.update_material_instance(instance)
        a.save(instance)
        _check_green_overrides(instance, held, present=True)


def _green_overrides(instance, names):
    found = {}
    for value in instance.get_editor_property('scalar_parameter_values'):
        name = str(value.get_editor_property('parameter_info').get_editor_property('name'))
        if name in names:
            found[name] = value.get_editor_property('parameter_value')
    return found


def _check_green_overrides(instance, names, present):
    found = _green_overrides(instance, names)
    if present and (set(found) != set(names) or any(v != 0 for v in found.values())):
        raise RuntimeError(f'{instance.get_name()}: the green mottle is not held ({found})')
    if not present and found:
        raise RuntimeError(f'{instance.get_name()}: the green mottle is still held ({found})')


def hold_green(course):
    """Keep the course's greens as they were while the owner reviews the mixed-tone green on Training: its own
    instances override the green mottle's amounts with 0 (course_turf.GREEN_MOTTLE_HELD)."""
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER) as a:
        _hold_green(a, course)
    ue.log(f'OPEN_GOLF_GREEN_MOTTLE_HELD {course}: {" ".join(turf.instance_names(course))}')


def release_green(course):
    """Give the course the shared instances' green mottle: remove exactly the overrides --hold-green made, keeping
    every other override (the course field and its placement)."""
    held = set(turf.green_mottle_held_parameters())
    with s.course_helpers(turf.mount(course), PROJECT / 'Plugins' / course / 'Content', OWNER) as a:
        for _, instance in _own_instances(course):
            kept = [value for value in instance.get_editor_property('scalar_parameter_values')
                    if str(value.get_editor_property('parameter_info').get_editor_property('name')) not in held]
            instance.set_editor_property('scalar_parameter_values', kept)
            a.MAT.update_material_instance(instance)
            a.save(instance)
            _check_green_overrides(instance, held, present=False)
    ue.log(f'OPEN_GOLF_GREEN_MOTTLE_RELEASED {course}: {" ".join(turf.instance_names(course))}')


def _save_map():
    if not ue.get_editor_subsystem(ue.LevelEditorSubsystem).save_current_level():
        raise RuntimeError('Could not save the map')


def blade_inputs(course):
    """The course's blade presets (course_turf.BLADE_PRESETS) and the swap of each shared blade material for its own."""
    presets = [s.required(turf.PRESETS + name) for name in turf.BLADE_PRESETS]
    materials = f'{turf.mount(course)}/{turf.FOLDER}/Materials/'
    remap = {s.required(turf.SHARED + shared): s.required(materials + own) for shared, own in turf.blade_remap(course).items()}
    return presets, remap


def preview(course, number):
    """Training's blades round one hole, with the course's blade materials, saved in the map's TurfPreview folder."""
    import ApplyTrainingTurf
    area = open_area(course)
    ApplyTrainingTurf.presets()  # Training's grass presets in full, with the edge overlap of 2026-12-01.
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
    """Training's blades over the whole course, baked into the map as Training's are, one actor per 64 m square."""
    area = open_area(course)
    presets, remap = blade_inputs(course)
    result = ue.OpenGolfTerrainBuilder.place_course_turf(area, presets, remap, turf.BLADES_FOLDER)
    # Unreal Python returns the out values, or None when the function returns false.
    if not result:
        raise RuntimeError('Course turf failed and the previous blades were kept; see the log')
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
    action.add_argument('--remove-blades', action='store_true')
    action.add_argument('--hold-green', action='store_true')
    action.add_argument('--release-green', action='store_true')
    args = parser.parse_args()
    if args.hold_green:
        hold_green(args.course)
    elif args.release_green:
        release_green(args.course)
    elif args.preview_hole:
        preview(args.course, args.preview_hole)
    elif args.remove_preview:
        remove_preview(args.course)
    elif args.blades:
        blades(args.course)
    elif args.remove_blades:
        remove_blades(args.course)
    else:
        apply(args.course)
