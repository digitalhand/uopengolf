# SPDX-License-Identifier: MIT
import ast
import re
import sys
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'blender'))
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse/Scripts'))
import asset_naming  # noqa: E402
import training_turf as training  # noqa: E402
import turf_roughs as roughs  # noqa: E402
from turf_rules import FOOTPRINTS, ROOTED_FAMILIES, TUFTS  # noqa: E402


class TrainingTurfTest(unittest.TestCase):
    def test_putting_green_uses_the_maintained_olive_tone(self):
        self.assertEqual(training.hex_tone('Green'), '576944')
        self.assertLess(training.hls('Green')[2], training.hls('FairwayLight')[2])

    def test_other_cuts_share_one_hue(self):
        hues = [training.hls(name)[0] for name in training.CUTS if name != 'Green']
        self.assertLess(max(hues) - min(hues), 2, hues)
        for name, (r, g, b) in training.TONES.items():
            if name == 'Green':
                continue
            self.assertAlmostEqual(r / g, training.HUE['RG'], msg=name)
            self.assertAlmostEqual(b / g, training.HUE['BG'], msg=name)

    def test_cuts_differ_by_lightness_with_the_first_cut_near_the_rough(self):
        g = training.GREEN
        fairway = (g['FairwayLight'] + g['FairwayDark']) / 2
        self.assertGreaterEqual(g['Green'], fairway)
        # Albedos: the first cut renders lighter than its albedo (side-lit blades), so it is authored near the rough,
        # even a little below it, to render between the rough and the fairway and closer to the rough, as the owner
        # described the collar. The rendered order is checked on captures (Docs/TurfWorkflow.md).
        self.assertGreater(fairway, g['FirstCut'])
        self.assertTrue(.8 * g['Rough'] <= g['FirstCut'] <= 1.2 * g['Rough'])
        # Authored, not rendered: the tall rough renders lighter than its albedo, so this ratio stays above the
        # rendered 1.2 the reference shows (measured on captures, Docs/TurfWorkflow.md).
        self.assertTrue(1.1 <= fairway / g['Rough'] <= 1.8)
        self.assertGreater(g['FairwayLight'], g['FairwayDark'])

    def test_tones_are_green_not_olive(self):
        # The reference renders rough and fairway at about 83 degrees; the earlier Training tones were olive (73-75).
        for name in training.CUTS:
            hue, _, saturation = training.hls(name)
            if name == 'Green':
                self.assertTrue(75 <= hue <= 90 and .18 <= saturation <= .30)
                continue
            self.assertTrue(80 <= hue <= 100, f'{name} hue {hue:.0f}')
            self.assertTrue(.3 <= saturation <= .7, f'{name} saturation {saturation:.2f}')
        self.assertEqual(len(training.hex_tone('Rough')), 6)

    def test_the_rough_rises_inside_the_field_range(self):
        self.assertTrue(training.check())
        self.assertLessEqual(training.FIRST_CUT_WIDTH_M + training.ROUGH_RISE_M, training.FIELD_FAIRWAY_RANGE_M)
        self.assertEqual(training.GATE_ON[0], 1)
        self.assertEqual(training.GATE_OFF[0], 0)
        self.assertEqual(training.GATE_ON[1:], training.GATE_OFF[1:])

    def test_mowed_families_have_rooted_meshes_and_never_stop_mowing(self):
        self.assertEqual(set(training.MOWED), set(ROOTED_FAMILIES))
        for name, preset in training.PRESETS.items():
            with self.subTest(preset=name):
                self.assertTrue(name.startswith('DA_Turf') and name.endswith('Grass'))
                if preset['family'] in training.MOWED:
                    self.assertTrue(preset['wind_motion'])
                    self.assertEqual(preset['wind_motion_disable_distance_m'], 0)
                    self.assertEqual(preset['rough_edge_taper_m'], 0)
                    self.assertIn(training.BLADES[preset['family']]['BladeZone'], training.ZONES.values())
        for rough in roughs.ROUGHS.values():
            self.assertIn(rough.tuft, TUFTS)
            self.assertIn(rough.blade, FOOTPRINTS)
        self.assertIn('FirstCutTraining', FOOTPRINTS)

    def test_placement_overlaps_each_mowing_line(self):
        first_cut = training.PRESETS['DA_TurfFirstCutTrainingGrass']
        rough_name, tuft_name = roughs.preset_names(training.ROUGH)
        rough = training.PRESETS[rough_name]
        fairway = training.PRESETS['DA_TurfFairwayTrainingGrass']
        # The first cut reaches past its outer line and the rough covers the band, so the fold, not the tiles, cuts.
        self.assertGreater(first_cut['maximum_distance_from_play_m'], training.FIRST_CUT_WIDTH_M)
        self.assertNotIn('minimum_distance_from_play_m', rough)
        self.assertEqual(fairway['boundary_clearance_m'], 0)
        self.assertEqual(rough['cull_distance_m'], 60)
        self.assertEqual(training.PRESETS[tuft_name]['cull_distance_m'], 150)
        self.assertEqual(training.SAMPLE_PRESETS[:3], ('DA_TurfFairwayTrainingGrass', 'DA_TurfTeeBoxTrainingGrass',
                                                       'DA_TurfCollarTrainingGrass'))
        # Training owns every preset it places; the shared collar preset other courses use is left alone.
        self.assertTrue(set(training.SAMPLE_PRESETS) <= set(training.PRESETS))
        self.assertIn('DA_TurfCollarGrass', training.UNBOUND_SHARED_PRESETS)
        self.assertNotIn('DA_TurfCollarGrass', training.BOUNDARY_KINDS)

    def test_boundary_kinds_and_ground_cuts(self):
        # Every placed preset grows on one boundary kind, and the C++ ground cut table matches the material's.
        self.assertEqual(set(training.SAMPLE_PRESETS), set(training.SAMPLE_PRESETS) & set(training.BOUNDARY_KINDS))
        for name, kind in training.BOUNDARY_KINDS.items():
            if name in training.PRESETS:
                self.assertEqual(training.PRESETS[name]['boundary_kind'], kind)
        self.assertGreater(training.FIRST_CUT_REACH_M, training.FIRST_CUT_WIDTH_M)
        cuts = ast.literal_eval(re.search(r'FIXED_CUTS = (\{[^}]*\})', (HERE / 'turf_field.py').read_text()).group(1))
        source = (HERE.parents[1] / 'OpenGolfCourse/Source/OpenGolfCourseEditor/Private/OpenGolfTerrainBoundaries.cpp').read_text()
        table = dict(re.findall(r'\{TEXT\("(\w+)"\), ([\d.]+)f\}', source[source.index('float GroundCut'):]))
        self.assertEqual({kind: float(value) for kind, value in table.items()}, {k: float(v) for k, v in cuts.items()})

    def test_folded_tiles_cross_region_edges_by_more_than_the_fold_moves_the_line(self):
        # The fold moves each blade's line by its jitter, half the ground's edge wobble and half an 8-bit step of the
        # fairway field; tiles must reach that far past an outline, or the line would show the tile grid where the
        # jitter pushes it outward.
        wobble = float(re.search(r"'EdgeWobbleM': ([\d.]+)", (HERE / 'turf_field.py').read_text()).group(1))
        field_step = 2 * training.FIELD_FAIRWAY_RANGE_M / 255
        self.assertGreaterEqual(roughs.EDGE_OVERLAP_M, training.EDGE_JITTER_M + wobble / 2 + field_step / 2)
        first_cut = training.PRESETS['DA_TurfFirstCutTrainingGrass']
        self.assertEqual(first_cut['edge_overlap_m'], roughs.EDGE_OVERLAP_M)
        self.assertEqual(first_cut['edge_overlap_surfaces'], roughs.FOLDED_SURFACES)
        self.assertEqual(training.PRESETS[roughs.preset_names(training.ROUGH)[0]]['edge_overlap_m'],
                         roughs.EDGE_OVERLAP_M)
        # Families without the fold keep the centre test: their blades would stand past the line. The fairway, tee box
        # and collar fold through their edge-folded Training instances, so they overlap like the rooted families.
        folded = set(training.EDGE_FOLDED.values())
        for name, preset in training.PRESETS.items():
            tiled = preset.get('placement_pattern', 'TILED') == 'TILED'
            if preset.get('blade_material'):
                self.assertIn(preset['family'], folded, name)
                self.assertEqual(preset['edge_overlap_m'], roughs.EDGE_OVERLAP_M, name)
            elif preset['family'] not in training.MOWED or not tiled:
                self.assertNotIn('edge_overlap_m', preset, name)
                self.assertNotIn('edge_overlap_surfaces', preset, name)

    def test_edge_folded_blades_fold_where_each_vertex_stands(self):
        # The maintained fairway and collar meshes store no roots, so their Training instances fold each vertex, from
        # the edge lines only (zone 1 keeps every blade inside its kind).
        for family, base in training.EDGE_FOLDED.items():
            self.assertEqual(training.INSTANCES[family], f'MI_Turf{family}Blades')
            self.assertNotIn(family, training.MOWED)
            self.assertEqual(training.EDGE_FOLDED_BLADES[family], {'BladeRooted': 0.0, 'BladeZone': training.ZONES['Fairway']})
        for name in ('DA_TurfFairwayTrainingGrass', 'DA_TurfTeeBoxTrainingGrass', 'DA_TurfCollarTrainingGrass'):
            preset = training.PRESETS[name]
            self.assertTrue(preset['wind_motion'], name)
            self.assertEqual(preset['wind_motion_disable_distance_m'], 0, name)
        seeds = [training.PRESETS[n].get('seed') for n in ('DA_TurfFairwayTrainingGrass', 'DA_TurfTeeBoxTrainingGrass',
                                                           'DA_TurfCollarTrainingGrass')]
        self.assertEqual(len(set(seeds)), 3)
        shading = (HERE / 'turf_shading.py').read_text()
        self.assertIn("'BladeRooted': 1.0", shading)
        self.assertIn('K>0.5?float3(R.x,R.y,-H.x):float3(0,0,0)', shading)
        edge = shading[shading.index('if (Edge>0.5)'):shading.index('d.xyz+=(N-0.5)*Wob;')]
        self.assertNotIn('tb', edge)

    def test_rough_blades_catch_light_but_short_cuts_stay_upright(self):
        rough = training.BLADES[roughs.ROUGHS[training.ROUGH].blade]
        first_cut = training.BLADES['FirstCutTraining']
        self.assertLess(rough['BladeNormalUp'], first_cut['BladeNormalUp'])
        self.assertGreater(rough['Specular'], first_cut['Specular'])
        self.assertLessEqual(rough['Roughness'], first_cut['Roughness'])
        # The self-shade lightens the root instead of the near-black thatch the flat carpet used.
        self.assertGreaterEqual(rough['BladeThatchTint'][1], .5)
        self.assertGreater(rough['FadeStartCm'], 1400)

    def test_training_places_the_primary_rough_and_keeps_both(self):
        self.assertEqual(training.ROUGH, 'Primary')
        placed = set(training.SAMPLE_PRESETS)
        self.assertTrue(set(roughs.preset_names('Primary')) <= placed)
        self.assertFalse(set(roughs.preset_names('Deep')) & placed)
        for key in roughs.ROUGHS:
            self.assertTrue(set(roughs.preset_names(key)) <= set(training.PRESETS), key)
        for family in roughs.FAMILIES:
            self.assertEqual(training.INSTANCES[family], roughs.INSTANCES[family])
            self.assertIn(family, training.MOWED)
        lightness = roughs.ROUGHS[training.ROUGH].lightness
        self.assertAlmostEqual(training.TONES['Rough'][1], training.GREEN['Rough'] * lightness)
        self.assertFalse(hasattr(training, 'ROUGH' + '_MOWING'))
        self.assertEqual(training.rough_preset(), '/OpenGolfSavanna/CutTurf/Presets/DA_TurfRoughPrimaryGrass')

    def test_source_uses_no_forbidden_words(self):
        text = Path(training.__file__).read_text().lower()
        for word in asset_naming.FORBIDDEN_WORDS:
            self.assertNotIn(word, text)


if __name__ == '__main__':
    unittest.main()
