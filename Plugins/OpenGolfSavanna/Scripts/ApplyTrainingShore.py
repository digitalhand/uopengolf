# SPDX-License-Identifier: MIT
"""Build the natural-bank shore and pond water every course's lakes share (training_shore.py).

    py "<project>/Plugins/OpenGolfSavanna/Scripts/ApplyTrainingShore.py"

Lays the shore into M_CutTurfRough and builds MI_TrainingPond, the murky pond water. Run it once, and again after
changing either in training_shore.py. ApplyCourseWater.py then gives a course's lakes the bank and the water.
"""
from pathlib import Path
import sys

import unreal as ue

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Plugins/OpenGolfCourse/Scripts'))
import BuildCutTurf as turf
import savanna_assets as s
import training_shore as shore

ROUGH = '/OpenGolfSavanna/CutTurf/Materials/M_CutTurfRough'


def materials():
    with s.course_helpers('/OpenGolfSavanna', turf.CONTENT, turf.OWNER) as a:
        rough = s.required(ROUGH)
        shore.shore_material(rough)
        a.finish_material(rough)
        shore.configure(s.required(shore.ROUGH_INSTANCE), None)
        water = shore.pond_material()
    ue.log(f'OPEN_GOLF_TRAINING_SHORE_MATERIALS_COMPLETE {ROUGH} {water.get_path_name()}')


if __name__ == '__main__':
    materials()
