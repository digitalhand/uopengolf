# SPDX-License-Identifier: MIT
"""Training's turf on a course map built in squares (first: Hunter Ranch), without touching Training's assets.

Pure Python, so the course field can be baked outside Unreal:

    python3 Plugins/OpenGolfSavanna/Scripts/course_turf.py bake HunterRanch

ApplyCourseTurf.py then imports the field and makes the course's own child material instances and surface presets
under /<Course>/Turf. The shared /OpenGolfSavanna/CutTurf instances stay bound to Training's field.

- Each ground instance is a child of a shared turf instance, with the course field, its bounds and the area's origin.
- Tees have their own preset and material: a child of the fairway turf whose analytic tee box covers everything, so
  the surface shader draws the finely cut Tee look on the tee pads. Tees stay out of the field's FAIRWAY channel, so
  no mowing passes or first cut grow round them. They still play as fairway.
- The rough is a child of the Training rough with the savanna desert mask replaced by plain white: rough everywhere.
"""
import argparse
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse' / 'Scripts'))
import course_corrections  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402
sys.path.insert(0, str(HERE))
import turf_palette as palette  # noqa: E402

COURSES = {'HunterRanch': {'map': '/HunterRanch/Course/L_HunterRanch', 'source': 'Saved/CourseDesign/HunterRanch'}}
# Courses that keep the old flat green while the owner reviews the mixed-tone green on Training (2026-12-10). Their own
# instances override the mottle's amounts with 0 (ApplyCourseTurf.py --hold-green), which ApplyCourseTurf.py re-applies
# on every run. Once approved: ApplyCourseTurf.py --release-green, then remove the course here.
GREEN_MOTTLE_HELD = frozenset({'HunterRanch'})
FIELD_SIZE = (4096, 4096)
FOLDER = 'Turf'
SHARED = '/OpenGolfSavanna/CutTurf/Materials/'
WHITE_MASK = '/OpenGolfSavanna/Shared/Textures/T_WhiteMask'
MOWING_COLLECTION = '/OpenGolfSavanna/CutTurf/Materials/MPC_TurfMowing'
# Layout surface -> course field channel. TEE is no channel, so tees get no passes and no first cut.
FIELD_SURFACES = {'fairway': 'FAIRWAY', 'tee': 'TEE', 'fringe': 'FRINGE', 'green': 'GREEN', 'bunker': 'SAND'}
# Layout surface -> (name part, shared parent instance, physical surface). The sand keeps the course kit's preset.
GROUND = {'rough': ('Rough', 'MI_TurfRough', 'ROUGH'), 'fairway': ('Fairway', 'MI_TurfFairway', 'FAIRWAY'),
          'tee': ('Tee', 'MI_TurfFairway', 'FAIRWAY'), 'fringe': ('Fringe', 'MI_TurfCollar', 'FRINGE'),
          'green': ('Green', 'MI_TurfGreen', 'GREEN')}
# Layout surfaces whose presets keep every blade off, as Training's tee box does: tee pads play as fairway but have
# no fairway blades, and no rough crosses onto them (UOpenGolfSurfacePreset::bKeepVegetationOff).
VEGETATION_FREE = frozenset({'tee'})
# Blade families the course's blades use, with their shared instances (Training's presets, Primary rough).
BLADES = {'Fairway': 'MI_TurfFairwayBlades', 'Collar': 'MI_TurfCollarBlades',
          'FirstCutTraining': 'MI_TurfFirstCutTrainingBlades', 'RoughPrimary': 'MI_TurfRoughPrimaryBlades',
          'RoughPrimaryTuft': 'MI_TurfRoughPrimaryTuftBlades'}
PRESETS = '/OpenGolfSavanna/CutTurf/Presets/'
# Training's vegetation presets that place a course's blades: the set the owner judged on Hunter Ranch's hole 1 on
# 2026-12-01. Training's own sample (training_turf.sample_presets) has since moved to its spline boundaries, and two of
# its presets do not fit a course built in squares: the tee box preset would place a second fairway layer (a course's
# tee pads keep every blade off instead), and Training's collar is folded along boundary lines the course lacks, so
# the course takes the shared unbound collar.
BLADE_PRESETS = ('DA_TurfFairwayTrainingGrass', 'DA_TurfCollarGrass', 'DA_TurfFirstCutTrainingGrass',
                 'DA_TurfRoughPrimaryGrass', 'DA_TurfRoughPrimaryTuftGrass')
# Training's edge-folded blade instances (training_turf.EDGE_FOLDED), set as a preset's blade material, and the family
# whose course instance replaces each: they fold along spline boundary lines a course built in squares doesn't have.
EDGE_FOLDED_BLADES = {'MI_TurfFairwayTrainingBlades': 'Fairway', 'MI_TurfCollarTrainingBlades': 'Collar'}
# Outliner folder of the course's baked blades.
BLADES_FOLDER = 'Terrain/CourseTurf'
NO_TEE_BOX = (0.0, 0.0, 0.0, 0.0)
WHOLE_TEE_BOX = (0.0, 0.0, 1.0e6, 1.0e6)


def mount(course):
    return '/' + course


def field_name(course):
    return f'T_{course}_CourseSurfaceField'


def ground_name(course, surface):
    return f'MI_{course}_Turf{GROUND[surface][0]}'


def blade_name(course, family):
    return f'MI_{course}_Turf{family}Blades'


def blade_remap(course):
    """Shared blade instance -> the course's own instance, for every blade material BLADE_PRESETS can place."""
    shared = {instance: family for family, instance in BLADES.items()}
    return {instance: blade_name(course, family) for instance, family in {**shared, **EDGE_FOLDED_BLADES}.items()}


def instance_names(course):
    """The course's own ground and blade material instances, all children of the shared turf instances."""
    return [ground_name(course, surface) for surface in GROUND] + [blade_name(course, family) for family in BLADES]


def green_mottle_held_parameters():
    """The parameters a held course overrides with 0: the green mottle's amounts."""
    return [palette.green_mottle_parameter(key) for key in palette.GREEN_MOTTLE_AMOUNTS]


def preset_name(course, surface):
    return f'DA_{course}_Turf{GROUND[surface][0]}'


def preset_path(course, surface):
    name = preset_name(course, surface)
    return f'{mount(course)}/{FOLDER}/Presets/{name}.{name}'


def recipe_turf(course):
    """The site recipe's "turf" block, read by build_course.py through course_recipe_turf.py."""
    return {'surface_presets': {surface: preset_path(course, surface) for surface in GROUND},
            'mowing_collection': MOWING_COLLECTION}


def source_folder(course):
    return PROJECT / COURSES[course]['source']


def turf_folder(course):
    """Where the baked field and its outlines are kept, outside Git."""
    return source_folder(course) / FOLDER


def built_layout(course):
    """The layout as build_course.py builds it: the prepared layout with the author's corrections."""
    folder = source_folder(course)
    recipe = json.loads((folder / 'recipe.json').read_text())
    layout = json.loads((folder / 'source_layout.json').read_text())
    return course_corrections.apply(layout, course_corrections.read(recipe))


def mask_spec(layout):
    """Course field outlines for turf_mask.py, in terrain metres (+X east, +Y south), in the layout's drawing order."""
    regions = [{'surface': FIELD_SURFACES[r['surface']], 'outline': [list(unreal_xy(p)) for p in r['outline_m']]}
               for r in layout['regions'] if r['surface'] in FIELD_SURFACES]
    if not any(r['surface'] == 'FAIRWAY' for r in regions):
        raise ValueError('The course needs a fairway outline for the turf field')
    return {'default_surface': 'ROUGH', 'regions': regions}


def region_surface(name):
    """Layout surface of a built region named "<surface>|<id>"; the play area is rough."""
    return name.split('|', 1)[0] if '|' in name else 'rough'


def same_spec(a, b, tolerance=1e-3):
    if len(a['regions']) != len(b['regions']):
        return False
    for x, y in zip(a['regions'], b['regions']):
        if x['surface'] != y['surface'] or len(x['outline']) != len(y['outline']):
            return False
        if any(abs(p[i] - q[i]) > tolerance for p, q in zip(x['outline'], y['outline']) for i in (0, 1)):
            return False
    return True


def field_overrides(surface):
    """Settings each ground instance takes on top of the course field: the tee box, and for the rough no desert."""
    vectors = {'TeeBoxM': WHOLE_TEE_BOX if surface == 'tee' else NO_TEE_BOX}
    textures = {'CourseMask': WHITE_MASK} if surface == 'rough' else {}
    scalars = {'NativeOnly': 0.0} if surface == 'rough' else {}
    return vectors, textures, scalars


def bake(course):
    import turf_mask  # NumPy, outside Unreal.
    folder = turf_folder(course)
    folder.mkdir(parents=True, exist_ok=True)
    spec = mask_spec(built_layout(course))
    (folder / 'course-field.json').write_text(json.dumps(spec) + '\n')
    info = turf_mask.write_field(spec, folder / f'{field_name(course)}.tga', *FIELD_SIZE)
    print(f'COURSE_TURF_FIELD_BAKED {folder / field_name(course)}.tga bounds {info["minimum"]} {info["maximum"]}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('action', choices=('bake',))
    parser.add_argument('course', choices=sorted(COURSES))
    args = parser.parse_args()
    bake(args.course)
