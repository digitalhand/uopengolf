# SPDX-License-Identifier: MIT
"""A course's baked blades come from Training's presets and wear only the course's own blade materials."""
import sys
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / 'blender'))
import course_turf as turf  # noqa: E402
import training_turf as training  # noqa: E402
import turf_roughs as roughs  # noqa: E402


class CourseBladesTest(unittest.TestCase):
    def test_presets_are_trainings_kit(self):
        for name in turf.BLADE_PRESETS:
            self.assertTrue((HERE.parent / 'Content/CutTurf/Presets' / f'{name}.uasset').is_file(), name)
        self.assertEqual(len(set(turf.BLADE_PRESETS)), len(turf.BLADE_PRESETS))

    def test_the_primary_rough_and_its_tufts_are_placed(self):
        for name in roughs.preset_names('Primary'):
            self.assertIn(name, turf.BLADE_PRESETS)

    def test_tee_pads_get_no_second_fairway_layer(self):
        # Training's tee box preset plays on fairway; a course's tee pads keep every blade off instead.
        self.assertNotIn('DA_TurfTeeBoxTrainingGrass', turf.BLADE_PRESETS)
        self.assertIn('tee', turf.VEGETATION_FREE)

    def test_every_blade_material_a_preset_sets_is_swapped(self):
        remap = turf.blade_remap('HunterRanch')
        for name in turf.BLADE_PRESETS:
            material = training.PRESETS.get(name, {}).get('blade_material')
            if material:
                self.assertIn(material, remap, name)

    def test_edge_folded_instances_match_training(self):
        self.assertEqual(turf.EDGE_FOLDED_BLADES,
                         {training.EDGE_INSTANCES[family]: shared for family, shared in training.EDGE_FOLDED.items()})

    def test_blades_wear_the_course_instances_apply_makes(self):
        remap = turf.blade_remap('HunterRanch')
        made = {turf.blade_name('HunterRanch', family) for family in turf.BLADES}
        self.assertEqual(set(remap.values()), made)
        for shared in turf.BLADES.values():
            self.assertEqual(remap[shared].replace('MI_HunterRanch_', 'MI_'), shared)


class GreenMottleHoldTest(unittest.TestCase):
    def test_only_known_courses_are_held(self):
        self.assertLessEqual(set(turf.GREEN_MOTTLE_HELD), set(turf.COURSES))

    def test_the_hold_covers_every_instance_the_course_owns(self):
        # Every one of the course's instances is a child of a shared turf instance, and each draws the field's green.
        names = turf.instance_names('HunterRanch')
        self.assertEqual(len(names), len(turf.GROUND) + len(turf.BLADES))
        content = HERE.parents[1] / 'HunterRanch/Content/Turf/Materials'
        for name in names:
            self.assertTrue((content / f'{name}.uasset').is_file(), name)

    def test_the_hold_zeroes_the_mottle_amounts_only(self):
        # The tints are harmless at zero amounts; holding them would also hide a later tint change.
        self.assertEqual(turf.green_mottle_held_parameters(),
                         ['GreenMottlePatchHue', 'GreenMottlePatchBright', 'GreenMottleSpeckle',
                          'GreenMottleSpeckleContrast'])


if __name__ == '__main__':
    unittest.main()
