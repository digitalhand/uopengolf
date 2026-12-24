# SPDX-License-Identifier: MIT
"""A course's baked blades come from Training's presets and wear only the course's own blade materials."""
import sys
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE / 'blender'))
import course_turf as turf  # noqa: E402
import training_turf as training  # noqa: E402
import turf_roughs as roughs  # noqa: E402


class CourseBladesTest(unittest.TestCase):
    def test_fringe_uses_the_masked_parent_on_every_course(self):
        self.assertIn('DA_TurfCollarGrass', turf.BLADE_PRESETS)
        for course in turf.COURSES:
            remap = turf.blade_remap(course)
            self.assertEqual(remap['MI_TurfCollarBlades'], turf.blade_name(course, 'Collar'))
            self.assertEqual(remap['MI_TurfCollarTrainingBlades'], remap['MI_TurfCollarBlades'])

    def test_green_and_fringe_share_the_unperturbed_field_edge(self):
        field = (HERE / 'turf_field.py').read_text()
        self.assertIn('d.xz+=n;', field)
        self.assertIn('eg=max(0.0025,fwidth(d.y))', field)
        shading = (HERE / 'turf_shading.py').read_text()
        mask = shading[shading.index('def fringe_mask'):shading.index('def enable_fringe_mask')]
        self.assertIn('if (D.z<0.5) return step(0.5,S.y)', mask)
        self.assertIn('if (D.z>2.5) return 1.0', mask)
        self.assertIn('D.z<1.5?max(D.x,D.y):min(D.x,D.y)', mask)
        self.assertIn('fringe_mask(material), ue.MaterialProperty.MP_OPACITY_MASK', shading)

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


class PracticeRangeTurfTest(unittest.TestCase):
    """The Training range's map: a rough inside its fairway, and neighbouring holes drawn without blades."""

    @staticmethod
    def box(x0, y0, x1, y1):
        return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]

    def layout(self):
        def region(rid, surface, *outline):
            return {'id': rid, 'surface': surface, 'outline_m': self.box(*outline)}
        return {'regions': [
            region('bare/1', 'bare', 5, -90, 30, -70), region('way/1', 'rough', -30, -75, 15, -45),
            region('way/2', 'fairway', -20, -40, 240, 40), region('way/3', 'fairway', 60, 120, 300, 160),
            region('way/4', 'rough', -18, -35, 18, 35), region('way/5', 'tee', -12, -30, 12, 30),
            region('tee/1/Blue', 'tee', -20, -90, -10, -85), region('tee/9/Blue', 'tee', 300, 300, 310, 310),
            region('way/6', 'green', -20, -68, 10, -50)],
            'practice_range': {'own_regions': ['way/1', 'way/2', 'way/4', 'way/5', 'way/6']}}

    def test_the_field_cuts_only_a_rough_drawn_over_a_fairway(self):
        spec = turf.mask_spec(self.layout())
        self.assertEqual([c['surface'] for c in spec['cuts']], ['FAIRWAY'])
        self.assertEqual(len(spec['cuts'][0]['outline']), 4)
        self.assertEqual(spec['cuts'][0]['outline'][0], [-18, 35])  # Terrain metres run south.
        self.assertNotIn('ROUGH', [r['surface'] for r in spec['regions']])

    def test_a_course_without_such_a_rough_bakes_the_field_it_did(self):
        layout = self.layout()
        layout['regions'] = [r for r in layout['regions'] if r['id'] != 'way/4']
        self.assertNotIn('cuts', turf.mask_spec(layout))

    def test_the_built_outlines_must_match_the_cuts_too(self):
        spec, other = turf.mask_spec(self.layout()), turf.mask_spec(self.layout())
        self.assertTrue(turf.same_spec(spec, other))
        other['cuts'][0]['outline'][0][0] += 1
        self.assertFalse(turf.same_spec(spec, other))
        other.pop('cuts')
        self.assertFalse(turf.same_spec(spec, other))

    def test_blades_grow_on_the_ranges_own_surfaces_and_keep_off_the_tees_and_desert_beside_them(self):
        self.assertEqual(turf.blade_regions(self.layout()),
                         {'bare|bare/1', 'rough|way/1', 'fairway|way/2', 'rough|way/4', 'tee|way/5', 'green|way/6',
                          'tee|tee/1/Blue'})

    def test_a_course_places_its_blades_as_its_recipe_says(self):
        self.assertEqual(turf.blade_mode({}), 'baked')
        self.assertEqual(turf.blade_mode({'turf': {'blades': 'runtime'}}), 'runtime')

    def test_a_practice_range_bakes_its_blades(self):
        # Only the bake keeps a range's blades to its own surfaces (blade_regions).
        practice = {'practice_range': {'own_regions': ['way/1']}}
        self.assertEqual(turf.blade_mode(practice), 'baked')
        with self.assertRaisesRegex(ValueError, 'practice range'):
            turf.blade_mode({**practice, 'turf': {'blades': 'runtime'}})

    def test_the_committed_recipes_say_how_their_blades_are_made(self):
        # Training's range keeps its bake; the courses place theirs while playing.
        self.assertEqual({course: turf.blade_mode(turf.recipe(course)) for course in turf.COURSES},
                         {'CampestreSanJose': 'runtime', 'HunterRanch': 'runtime', 'TrainingRange': 'baked'})

    def test_every_region_of_a_course_takes_blades(self):
        layout = self.layout()
        layout.pop('practice_range')
        self.assertIsNone(turf.blade_regions(layout))

    def test_every_course_with_a_recipe_is_a_course_the_turf_tools_know(self):
        with TemporaryDirectory() as scratch:
            for name in ('NineHoles.json', 'Desert.json', 'README.md'):
                (Path(scratch) / name).write_text('{}', encoding='utf-8')
            self.assertEqual(turf.courses(Path(scratch)), {
                'Desert': {'map': '/Desert/Course/L_Desert', 'source': 'Saved/CourseDesign/Desert'},
                'NineHoles': {'map': '/NineHoles/Course/L_NineHoles', 'source': 'Saved/CourseDesign/NineHoles'}})
        self.assertEqual(turf.COURSES, turf.courses())

    def test_a_course_whose_field_is_not_baked_names_the_missing_files(self):
        with TemporaryDirectory() as scratch:
            folder = Path(scratch)
            field = turf.field_name('NineHoles')
            self.assertEqual(turf.missing_field_files('NineHoles', folder),
                             ['course-field.json', f'{field}.json', f'{field}.tga'])
            for name in ('course-field.json', f'{field}.json', f'{field}.tga'):
                (folder / name).write_text('', encoding='utf-8')
            self.assertEqual(turf.missing_field_files('NineHoles', folder), [])

    def test_the_course_tool_only_reads_the_shared_presets(self):
        # ApplyTrainingTurf.presets() rebuilds and saves every shared preset, for every course and Training.
        self.assertNotIn('ApplyTrainingTurf', (HERE / 'ApplyCourseTurf.py').read_text(encoding='utf-8'))

    def test_only_training_is_unmown_and_keeps_the_light_pass(self):
        self.assertEqual(turf.UNMOWN, {'TrainingRange'})
        self.assertEqual(turf.mowing_overrides('TrainingRange'),
                         {'TrainingFairwayDark': (*training.TONES['FairwayLight'], 1.0)})
        for course in set(turf.COURSES) - turf.UNMOWN:
            self.assertEqual(turf.mowing_overrides(course), {})

    def test_the_range_is_a_course_the_turf_tools_know(self):
        self.assertEqual(turf.COURSES['TrainingRange']['map'], '/TrainingRange/Course/L_TrainingRange')


if __name__ == '__main__':
    unittest.main()
