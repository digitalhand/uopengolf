# SPDX-License-Identifier: MIT
"""Give Training's existing pond a natural bank: turf all round it, down to a short steep soil face that is wet and
stained at the waterline, over murky water (training_shore.NATURAL_BANK, POND_LOOK).

In the editor's Python console with L_SavannaRange open (or headless, as MigrateTrainingWater.py):

    py ".../ApplyTrainingShore.py" --materials   Lays the shore into M_CutTurfRough (training_shore.py) and builds the
                                                 pond's water, MI_TrainingPond. Once, and again after changing either.
    py ".../ApplyTrainingShore.py"               Gives Water_TrainingPond its natural bank and water, fits its level
                                                 to the banks, then rebuilds Training's turf in full (TrainingSplines.py):
                                                 the carved bank, the grass and the shore field. Saves the map.
    py ".../ApplyTrainingShore.py" --preview     The same, rebuilding as after a boundary edit, and leaves the map
                                                 unsaved for review (generated ground and textures still save).

Change them later on the water body (Details > Water): the turf regenerates as after a boundary edit, but press Fit
Level To Banks after changing the freeboard.
"""
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import asset_naming as names
import BuildCutTurf as turf
import savanna_assets as s
import training_shore as shore

MAP = '/Game/UOpenGolf/Maps/L_SavannaRange'
POND = names.water_body('TrainingPond')
ROUGH = '/OpenGolfSavanna/CutTurf/Materials/M_CutTurfRough'


def materials():
    with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER) as a:
        rough = s.required(ROUGH)
        shore.shore_material(rough)
        a.finish_material(rough)
        shore.configure(s.required(shore.ROUGH_INSTANCE), None)
        water = shore.pond_material()
    ue.log(f'OPEN_GOLF_TRAINING_SHORE_MATERIALS_COMPLETE {ROUGH} {water.get_path_name()}')


def pond():
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    if not world or world.get_path_name().split('.')[0] != MAP:
        ue.get_editor_subsystem(ue.LevelEditorSubsystem).load_level(MAP)
    bodies = [actor for actor in ue.get_editor_subsystem(ue.EditorActorSubsystem).get_all_level_actors()
              if actor.get_actor_label() == POND]
    if len(bodies) != 1:
        raise RuntimeError(f'Expected one {POND} in {MAP}; run MigrateTrainingWater.py first')
    return bodies[0]


def apply(preview=False):
    body = pond()
    water = ue.load_asset(shore.POND_PATH)
    if not water:
        raise RuntimeError(f'{shore.POND_PATH} is missing; run with --materials first')
    body.modify()
    body.set_editor_property('water_material', water)
    shore.apply_natural_bank(body)
    ue.log(f'{POND}: natural bank, level {body.get_level_cm():.1f} cm; rebuilding Training turf'
           + (' (preview: the map is left unsaved)' if preview else ''))
    import TrainingSplines
    TrainingSplines.regenerate(preview)


if __name__ == '__main__':
    if '--materials' in sys.argv:
        materials()
    else:
        apply('--preview' in sys.argv)
