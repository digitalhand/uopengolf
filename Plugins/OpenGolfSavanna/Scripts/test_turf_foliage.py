# SPDX-License-Identifier: MIT
import math
from pathlib import Path
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1] / "OpenGolfCourse/Scripts"))
sys.path.insert(0, str(HERE / "blender"))
import asset_naming
import turf_foliage as foliage
from turf_rules import CIRCLES, blades, circle_blades


class TurfFoliageTest(unittest.TestCase):
    def test_every_round_clump_variant_has_a_foliage_type(self):
        types = foliage.foliage_types()
        self.assertEqual(len(types), sum(len(sizes) for sizes in CIRCLES.values()) * foliage.VARIANTS)
        self.assertEqual(len({t['name'] for t in types}), len(types))
        first = types[0]
        self.assertEqual(first['name'], 'FT_TurfFairway_Circle40cm_01')
        self.assertEqual(first['folder'], 'CutTurf/FoliageTypes/Fairway')
        self.assertEqual(first['mesh'], '/OpenGolfSavanna/CutTurf/Meshes/Fairway/SM_TurfFairway_Circle40cm_01')

    def test_names_follow_the_content_rules(self):
        self.assertEqual(asset_naming.CLASS_PREFIXES['FoliageType_InstancedStaticMesh'], 'FT_')
        for spec in foliage.foliage_types():
            self.assertEqual(asset_naming.problems(spec['name']), [], spec['name'])
            self.assertEqual(asset_naming.problems(spec['mesh'].rsplit('/', 1)[1]), [], spec['mesh'])

    def test_four_variants_together_cover_the_painted_area(self):
        # Feathered edges need overlap: together the four variants place COVERAGE times the painted area in full-density
        # patch area (a patch's blades over the tile density).
        for family, sizes in CIRCLES.items():
            for diameter, label in sizes:
                variants = [t for t in foliage.foliage_types() if t['family'] == family and t['diameter_m'] == diameter]
                patches_per_m2 = sum(t['density'] for t in variants) / foliage.DENSITY_AREA_M2
                full_area = math.pi * (diameter / 2) ** 2 * foliage.PATCH_AREA_SHARE
                with self.subTest(family=family, diameter=diameter):
                    self.assertEqual(len(variants), 4)
                    self.assertAlmostEqual(patches_per_m2 * full_area, foliage.COVERAGE, places=2)
                    self.assertTrue(all(0 < t['radius_cm'] < diameter * 50 for t in variants))
        self.assertEqual(foliage.COVERAGE, 2.0)

    def test_patch_area_share_matches_the_generator(self):
        # PATCH_AREA_SHARE is how much of the nominal disc a feathered patch fills at tile density.
        for family, sizes in CIRCLES.items():
            tile = sum(len(list(blades(family, (.25, .25), seed))) for seed in (1731, 1732)) / (2 * .25 ** 2)
            for diameter, _ in sizes:
                count = sum(len(list(circle_blades(family, diameter, seed))) for seed in (1731, 1732, 1733, 1734)) / 4
                share = count / (tile * math.pi * (diameter / 2) ** 2)
                with self.subTest(family=family, diameter=diameter):
                    self.assertLess(abs(share - foliage.PATCH_AREA_SHARE), .06, f'{share:.2f}')

    def test_painted_patches_draw_like_the_scripted_course_grass(self):
        # Same cull as course grass (from 75% of the distance), no sink beyond the mesh's own, up to 35 degree slopes.
        for spec in foliage.foliage_types():
            distance = foliage.CULL_DISTANCE_M[spec['family']] * 100
            self.assertEqual(spec['cull_distance_cm'], (round(distance * .75), round(distance)))
            self.assertEqual(spec['z_offset_cm'], (0.0, 0.0))
            self.assertEqual(spec['ground_slope_deg'], (0.0, 35))
            self.assertEqual(spec['scale'], (.9, 1.1))
        self.assertEqual(foliage.CULL_DISTANCE_M, {'Fairway': 10, 'Collar': 10, 'Rough': 24})


if __name__ == '__main__':
    unittest.main()
