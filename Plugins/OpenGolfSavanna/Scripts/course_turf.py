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
- A practice range in TEE_WEAR has a worn, sandy tee (tee_wear.py), drawn by its own copy of the shared material.
- The rough is a child of the Training rough with the savanna desert mask replaced by plain white: rough everywhere.
"""
import argparse
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse' / 'Scripts'))
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / 'blender'))
import course_corrections  # noqa: E402
import course_recipe_turf  # noqa: E402
from course_coordinates import unreal_xy  # noqa: E402
import tee_wear  # noqa: E402
import training_turf  # noqa: E402

RECIPES = PROJECT / 'Assets/Data/CourseDesign'


def courses(recipes=RECIPES):
    """Every course with a site recipe, <Course>.json, and where its map and its prepared source are."""
    return {path.stem: {'map': f'/{path.stem}/Course/L_{path.stem}', 'source': f'Saved/CourseDesign/{path.stem}'}
            for path in sorted(recipes.glob('*.json'))}


COURSES = courses()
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
# Practice ranges whose tee is worn to sandy patches (tee_wear.py). Only the range's own tee is worn, never the tees of
# the holes round it. Campestre draws the same range tee, but keeps the shared look until the owner approves this one.
TEE_WEAR = frozenset({'TrainingRange'})
# Maps whose fairways show no mowing passes: both pass tones are the light one, on the ground and the blades.
UNMOWN = frozenset({'TrainingRange'})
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
# A practice range's blades keep off the scenery's tees and bare ground this close to its own surfaces: its rough band
# reaches 12 m from play.
BLADE_KEEP_OFF_M = 20.0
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


def worn_material_name(course):
    """The course's own copy of the shared turf material, with the worn tee's layers."""
    return f'M_{course}_WornTee'


def worn_tee_box(course, layout):
    """tee_wear.box round the range's own tee, in terrain metres; None for a course without a worn tee."""
    if course not in TEE_WEAR:
        return None
    tee = layout['practice_range']['parts']['tee']
    outline = next(r['outline_m'] for r in layout['regions'] if r['id'] == tee and r['surface'] == 'tee')
    return tee_wear.box([unreal_xy(p) for p in outline])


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


def missing_field_files(course, folder=None):
    """The files of the course's baked field that are not there yet (bake)."""
    folder = folder or turf_folder(course)
    names = ('course-field.json', f'{field_name(course)}.json', f'{field_name(course)}.tga')
    return [name for name in names if not (folder / name).is_file()]


def recipe(course, recipes=RECIPES):
    """The course's committed site recipe, <Course>.json."""
    return json.loads((recipes / f'{course}.json').read_text(encoding="utf-8"))


def built_layout(course):
    """The layout as build_course.py builds it: the prepared layout with the author's corrections."""
    folder = source_folder(course)
    recipe = json.loads((folder / 'recipe.json').read_text(encoding="utf-8"))
    layout = json.loads((folder / 'source_layout.json').read_text(encoding="utf-8"))
    return course_corrections.apply(layout, course_corrections.read(recipe))


def mask_spec(layout):
    """Course field outlines for turf_mask.py, in terrain metres (+X east, +Y south), in the layout's drawing order."""
    regions = [{'surface': FIELD_SURFACES[r['surface']], 'outline': [list(unreal_xy(p)) for p in r['outline_m']]}
               for r in layout['regions'] if r['surface'] in FIELD_SURFACES]
    if not any(r['surface'] == 'FAIRWAY' for r in regions):
        raise ValueError('The course needs a fairway outline for the turf field')
    return with_cuts({'default_surface': 'ROUGH', 'regions': regions},
                     [(r['surface'], [list(unreal_xy(p)) for p in r['outline_m']]) for r in layout['regions']])


def with_cuts(spec, drawn):
    """spec with the roughs drawn over a fairway (after one, in drawn's (surface, outline) order) cut out of its
    FAIRWAY channel, as practice_range.make_layout draws the one round a range's tee. A course draws its roughs first
    and gets none."""
    fairways = [i for i, (surface, _) in enumerate(drawn) if surface == 'fairway']
    cuts = [{'surface': 'FAIRWAY', 'outline': outline} for i, (surface, outline) in enumerate(drawn)
            if surface == 'rough' and fairways and i > fairways[0]]
    return {**spec, 'cuts': cuts} if cuts else spec


def _box(outline):
    xs, ys = zip(*outline)
    return min(xs), min(ys), max(xs), max(ys)


def _gap(a, b):
    """Metres between two boxes; 0 where they overlap."""
    return max(0.0, b[0] - a[2], a[0] - b[2], b[1] - a[3], a[1] - b[3])


def blade_regions(layout):
    """Names of the built regions a practice range's blades are placed by: its own surfaces, and the tees and bare
    ground close to them, which keep blades off. The holes round it are scenery without 3D grass. None for a course,
    whose every region counts."""
    practice = layout.get('practice_range')
    if not practice:
        return None
    own = [_box(r['outline_m']) for r in layout['regions'] if r['id'] in practice['own_regions']]
    return {f"{r['surface']}|{r['id']}" for r in layout['regions'] if r['id'] in practice['own_regions'] or
            (r['surface'] in (*VEGETATION_FREE, 'bare') and any(_gap(_box(r['outline_m']), b) < BLADE_KEEP_OFF_M for b in own))}


def blade_mode(recipe):
    """How the course's blades are made (course_recipe_turf.blades): "baked" into the map or "runtime", placed while
    playing. A practice range bakes them: only the bake keeps them to its own surfaces (blade_regions)."""
    mode = course_recipe_turf.blades(recipe)
    if mode == 'runtime' and recipe.get('practice_range'):
        raise ValueError('A practice range\'s blades grow on its own surfaces only, which only the bake does: '
                         'leave out its recipe\'s turf "blades": "runtime"')
    return mode


def region_surface(name):
    """Layout surface of a built region named "<surface>|<id>"; the play area is rough."""
    return name.split('|', 1)[0] if '|' in name else 'rough'


def same_spec(a, b, tolerance=1e-3):
    ours, theirs = ([*spec['regions'], *spec.get('cuts', ())] for spec in (a, b))
    if len(a['regions']) != len(b['regions']) or len(ours) != len(theirs):
        return False
    for x, y in zip(ours, theirs):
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


def mowing_overrides(course):
    """Instance settings that take the mowing passes off a map in UNMOWN, leaving the light pass everywhere."""
    return {'TrainingFairwayDark': (*training_turf.TONES['FairwayLight'], 1.0)} if course in UNMOWN else {}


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
