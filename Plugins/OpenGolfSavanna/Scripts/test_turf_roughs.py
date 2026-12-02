# SPDX-License-Identifier: MIT
import re
import sys
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE / 'blender'))
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse/Scripts'))
import asset_naming  # noqa: E402
import turf_roughs as roughs  # noqa: E402
from turf_rules import FOOTPRINTS, ROOTED_FAMILIES, ROOTED_SURFACES, TUFTS, blades, tuft_layout  # noqa: E402


def tallest_mm(family, scale=1.0):
    spec = ROOTED_SURFACES[family]
    return spec.height * spec.height_range[1] * scale * 1000


def shortest_mm(family, scale=1.0):
    spec = ROOTED_SURFACES[family]
    return spec.height * spec.height_range[0] * scale * 1000


class RoughKitTest(unittest.TestCase):
    def test_kit_has_a_primary_and_a_deep_rough_with_generic_names(self):
        self.assertEqual(set(roughs.ROUGHS), {'Primary', 'Deep'})
        for key, rough in roughs.ROUGHS.items():
            with self.subTest(rough=key):
                self.assertEqual(rough.blade, f'Rough{key}')
                self.assertEqual(rough.tuft, f'Rough{key}Tuft')
                names = [*roughs.preset_names(key), *(roughs.INSTANCES[f] for f in (rough.blade, rough.tuft))]
                for name in names:
                    self.assertEqual(asset_naming.problems(name), [], name)
                    self.assertNotIn('Training', name)
        self.assertEqual(roughs.preset_names('Primary'), ('DA_TurfRoughPrimaryGrass', 'DA_TurfRoughPrimaryTuftGrass'))
        self.assertEqual(roughs.INSTANCES['RoughDeep'], 'MI_TurfRoughDeepBlades')

    def test_every_kit_family_has_rooted_meshes(self):
        for family in roughs.FAMILIES:
            self.assertIn(family, ROOTED_FAMILIES)
        for rough in roughs.ROUGHS.values():
            self.assertIn(rough.blade, FOOTPRINTS)
            self.assertIn(rough.tuft, TUFTS)

    def test_primary_rough_is_pga_height(self):
        primary = roughs.ROUGHS['Primary']
        self.assertGreaterEqual(shortest_mm(primary.blade), 64)
        self.assertLessEqual(tallest_mm(primary.blade), 101)
        # Mown rough has no tufts above its mowing height, even at the largest placement scale.
        self.assertLessEqual(tallest_mm(primary.tuft, primary.tuft_scale[1]), 115)

    def test_documented_heights_are_the_generated_tip_heights(self):
        # Blades bend, so their tips stand a little lower than their length; the kit records measured tip heights.
        for key, rough in roughs.ROUGHS.items():
            tips = [max(v[2] for v in r) * 1000 for seed in range(1731, 1735) for r in blades(rough.blade, (.5, .5), seed)]
            tufts = [max(v[2] for v in b.vertices) * 1000 for seed in range(1731, 1735)
                     for b in tuft_layout(rough.tuft, .18, seed)]
            with self.subTest(rough=key):
                self.assertLessEqual(abs(min(tips) - rough.blade_mm[0]), 2)
                self.assertLessEqual(abs(max(tips) - rough.blade_mm[1]), 2)
                self.assertLessEqual(abs(min(tufts) - rough.tuft_mm[0]), 2)
                self.assertLessEqual(abs(max(tufts) - rough.tuft_mm[1]), 2)

    def test_deep_rough_is_the_saved_2026_11_30_rough(self):
        deep = roughs.ROUGHS['Deep']
        spec, tuft = ROOTED_SURFACES[deep.blade], ROOTED_SURFACES[deep.tuft]
        self.assertEqual((spec.height, spec.width, spec.clump_spacing, spec.clump_blades, spec.filler_fraction,
                          spec.droop, spec.height_range, spec.lean_range, spec.width_range, spec.clump_radius),
                         (.115, .0052, .12, (40, 72), .8, .35, (.71, 1.30), (.08, .25), (.67, 1.44), .05))
        self.assertEqual((tuft.height, tuft.width, tuft.height_range), (.165, .0055, (.7, 1.3)))
        self.assertEqual(deep.tuft_scale, (1.1, 1.45))
        self.assertEqual(deep.lightness, 1.0)

    def test_presets_are_rooted_and_keep_the_draw_distances(self):
        for key, rough in roughs.ROUGHS.items():
            blade_name, tuft_name = roughs.preset_names(key)
            presets = roughs.presets(key, first_cut_width_m=1.5, band_m=12.0)
            self.assertEqual(set(presets), {blade_name, tuft_name})
            blade, tuft = presets[blade_name], presets[tuft_name]
            for preset in (blade, tuft):
                self.assertTrue(preset['wind_motion'])
                self.assertEqual(preset['wind_motion_disable_distance_m'], 0)
                self.assertEqual(preset['rough_edge_taper_m'], 0)
                self.assertEqual(preset['maximum_distance_from_play_m'], 12.0)
                self.assertEqual(preset['surface'], 'ROUGH')
            self.assertEqual(blade['family'], rough.blade)
            self.assertEqual(tuft['family'], rough.tuft)
            self.assertEqual(blade['cull_distance_m'], 60)
            self.assertEqual(tuft['cull_distance_m'], 150)
            self.assertEqual(tuft['placement_pattern'], 'RANDOM_SEPARATED')
            self.assertEqual(tuft['scale_range'], rough.tuft_scale)
            self.assertEqual(tuft['minimum_distance_from_play_m'], 1.5 + roughs.TUFT_START_M)
            self.assertNotIn('minimum_distance_from_play_m', blade)
        with self.assertRaises(ValueError):
            roughs.presets('Primary', first_cut_width_m=1.5, band_m=1.0)
        with self.assertRaises(KeyError):
            roughs.presets('Fescue', first_cut_width_m=1.5, band_m=12.0)

    def test_tiled_blades_cross_region_edges_for_the_fold(self):
        # 2026-12-01: edge tiles judged at their centre stopped the rough on a 12.5 cm staircase that the fold cannot
        # fill (owner screenshots). Tiled blades overlap each outline; the material trims them along the field.
        self.assertTrue(0 < roughs.EDGE_OVERLAP_M <= .25)  # UOpenGolfVegetationPreset::EdgeOverlapM's ClampMax
        for key in roughs.ROUGHS:
            blade_name, tuft_name = roughs.preset_names(key)
            presets = roughs.presets(key, first_cut_width_m=1.5, band_m=12.0)
            self.assertEqual(presets[blade_name]['edge_overlap_m'], roughs.EDGE_OVERLAP_M)
            self.assertEqual(presets[blade_name]['edge_overlap_surfaces'], roughs.FOLDED_SURFACES)
            # Tufts are scattered with clearance, not tiled, so they keep away from every edge.
            self.assertNotIn('edge_overlap_m', presets[tuft_name])
            self.assertNotIn('edge_overlap_surfaces', presets[tuft_name])

    def test_tiles_cross_only_onto_surfaces_the_blade_material_folds(self):
        # A rough blade rooted on any other surface would stand there: the fold tests the fairway, fringe and sand
        # field channels and the tee box, never the green (Training's greens sit inside a fringe ring).
        import turf_mask
        self.assertEqual([surface for surface, _ in turf_mask.CHANNELS], ['FAIRWAY', 'GREEN', 'FRINGE', 'SAND'])
        hlsl = (HERE / 'turf_shading.py').read_text().split('BLADE_MOWING_HLSL = ', 1)[1].split("'''", 2)[1]
        folded = {'FAIRWAY': 'bool fairway=dx<0.0', 'FRINGE': 'dz<0.0', 'SAND': 'd.w<0.0'}
        self.assertEqual(set(roughs.FOLDED_SURFACES), set(folded))
        for surface, test in folded.items():
            self.assertIn(test, hlsl, surface)
        self.assertNotIn('d.y', hlsl)
        self.assertNotIn('ROUGH', roughs.FOLDED_SURFACES)

    def test_blades_fold_in_the_rough_zone_and_fade_late(self):
        for family in roughs.FAMILIES:
            look = roughs.BLADES[family]
            self.assertEqual(look['BladeZone'], roughs.ROUGH_ZONE)
            self.assertLess(look['BladeNormalUp'], 1)
            self.assertGreaterEqual(look['BladeThatchTint'][1], .5)
        for rough in roughs.ROUGHS.values():
            self.assertEqual(roughs.BLADES[rough.blade]['FadeEndCm'], 5800)
            self.assertEqual(roughs.BLADES[rough.tuft]['FadeEndCm'], 14500)

    def test_rough_never_has_mow_lines(self):
        # Owner rule (2026-11-30): mow lines on rough are unusual and unrealistic, on any course.
        mowing = re.compile('mow(ing)?(pass|contrast|line|stripe)', re.IGNORECASE)
        for family in roughs.FAMILIES:
            self.assertFalse([k for k in roughs.BLADES[family] if mowing.search(k)], family)
        for key in roughs.ROUGHS:
            for preset in roughs.presets(key, first_cut_width_m=1.5, band_m=12.0).values():
                self.assertFalse([k for k in preset if mowing.search(k)])
        self.assertIs(roughs.MOW_LINES, False)
        source = (HERE / 'turf_field.py').read_text()
        rough_hlsl = source.split('ROUGH_SAMPLE_HLSL = ', 1)[1].split("'''", 2)[1]
        for term in ('Direction', 'cos(', 'phase', 'stripe', 'Amount'):
            self.assertNotIn(term, rough_hlsl)
        # No script sets a rough mowing parameter (the name is built here so this file does not match itself).
        name = 'Rough' + 'Mowing'
        for path in HERE.rglob('*.py'):
            self.assertNotIn(name, path.read_text(), path.name)

    def test_source_uses_no_forbidden_words(self):
        text = Path(roughs.__file__).read_text().lower()
        for word in asset_naming.FORBIDDEN_WORDS:
            self.assertNotIn(word, text)


if __name__ == '__main__':
    unittest.main()
