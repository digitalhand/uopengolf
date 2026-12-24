# SPDX-License-Identifier: MIT
"""The Training tee's wear: sandy along the hitting line, scattered scrapes elsewhere, and only on the range's own tee."""
import json
from pathlib import Path
import sys
import unittest

try:
    import numpy as np
except ImportError:
    np = None

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import course_turf as turf  # noqa: E402
import tee_wear as wear  # noqa: E402

LAYOUT = json.loads((turf.RECIPES / 'TrainingRange/source_layout.json').read_text(encoding='utf-8'))
BOX = turf.worn_tee_box('TrainingRange', LAYOUT)


class WornBoxTest(unittest.TestCase):
    def test_the_box_holds_the_ranges_tee_and_no_other(self):
        def inside(point):
            x, y = turf.unreal_xy(point)
            return abs(x - BOX[0]) <= BOX[2] and abs(y - BOX[1]) <= BOX[3]
        own = LAYOUT['practice_range']['parts']['tee']
        tees = [r for r in LAYOUT['regions'] if r['surface'] == 'tee']
        self.assertGreater(len(tees), 1)
        for region in tees:
            check = all if region['id'] == own else any
            self.assertEqual(check(map(inside, region['outline_m'])), region['id'] == own, region['id'])

    def test_only_the_training_tee_is_worn(self):
        self.assertEqual(turf.TEE_WEAR, {'TrainingRange'})
        for course in set(turf.COURSES) - turf.TEE_WEAR:
            self.assertIsNone(turf.worn_tee_box(course, {}))
            self.assertEqual(turf.GROUND['tee'][1], 'MI_TurfFairway')

    def test_the_shader_uses_every_setting_of_the_reference(self):
        code = wear.mask_hlsl()
        for value in (wear.LINE_THRESHOLD, wear.FAR_THRESHOLD, wear.LINE_WIDTH_M, wear.PALE_PATCH, wear.DARK_PATCH):
            self.assertIn(str(value), code)
        for value in (wear.EDGE, wear.EDGE_HEIGHT):
            self.assertIn(str(value), wear.BLEND_HLSL)
        for value in (wear.SCAN_MEAN, wear.HOLLOW, wear.HOLLOW_SHADE, wear.RIM_SHADE):
            self.assertIn(str(value), wear.COLOR_HLSL)
        self.assertEqual(code.count('n+='), len(wear.OCTAVES))
        every = code + wear.BLEND_HLSL + wear.COLOR_HLSL + wear.normal_hlsl() + ''.join(map(wear.uv_hlsl, wear.SCANS.values()))
        self.assertNotIn('--', every)  # A negative number after a minus would read as a decrement.


    def test_every_scan_is_pinned_and_large_enough_to_see(self):
        import FetchAmbientCG
        import FetchPolyHaven
        for name, scan in wear.SCANS.items():
            pins = {'ambientCG': FetchAmbientCG, 'Poly Haven': FetchPolyHaven}[scan['source']].ASSETS
            self.assertIn(scan['asset'], pins, name)
            self.assertGreaterEqual(scan['size_m'], 1.0, name)
        self.assertEqual(len({scan['turn'] for scan in wear.SCANS.values()}), len(wear.SCANS))
        self.assertLessEqual(set(wear.RELIEF_SCANS), set(wear.SCANS))


@unittest.skipUnless(np, 'needs NumPy')
class WearPatternTest(unittest.TestCase):
    STEP = .05

    @classmethod
    def setUpClass(cls):
        cls.x, cls.y = np.meshgrid(np.arange(-13, 13, cls.STEP), np.arange(-34, 43, cls.STEP), indexing='ij')
        cls.sand = wear.sand_cover(cls.x, cls.y, BOX)

    def share(self, low, high):
        return self.sand[(self.x >= low) & (self.x < high)].mean()

    def test_a_third_of_the_hitting_line_is_sand(self):
        self.assertAlmostEqual(self.share(-1, 3), .35, delta=.05)

    def test_the_wear_thins_to_scrapes_at_the_front_and_back(self):
        for low, high in ((-13, -9), (9, 13)):
            self.assertAlmostEqual(self.share(low, high), .04, delta=.025)
        self.assertLess(self.share(5, 8), self.share(-1, 3) / 2)

    def test_nothing_is_worn_outside_the_box(self):
        x, y = np.meshgrid(np.arange(20, 40, .1), np.arange(-60, 60, .1))
        self.assertEqual(wear.sand_cover(x, y, BOX).max(), 0)

    def test_patches_are_wider_along_the_line_than_down_the_range(self):
        bare = self.sand[(self.x[:, 0] > -1) & (self.x[:, 0] < 3)] > .4
        crossings = [np.abs(np.diff(bare.astype(int), axis=axis)).mean() for axis in (0, 1)]
        self.assertGreater(crossings[0], crossings[1])

    def scans(self, shape, spread):
        """Stand-in scans: grey grain around the mean, partly brighter on higher ground as the real ones are
        (correlation .3 to .6), and heights spread evenly."""
        rng = np.random.default_rng(1)
        heights = {name: rng.random(shape) for name in wear.SCANS}
        return {name: np.dstack([wear.SCAN_MEAN * (1 + spread * (.4 * h + .6 * rng.random(shape) - .5))] * 3 + [h]) for name, h in heights.items()}

    def test_the_scans_heights_fray_the_sand_but_keep_its_share(self):
        x, y = np.meshgrid(np.arange(-1, 3, .02), np.arange(-34, 43, .02), indexing='ij')
        far = wear.sand_cover(x, y, BOX)
        near = wear.cover(x, y, BOX, *(s[..., 3] for s in self.scans(x.shape, 0).values()))[0]
        self.assertAlmostEqual(near.mean(), far.mean(), delta=.03)
        self.assertGreater(np.abs(near - far).mean(), .02)

    def test_the_grass_blends_pale_and_dark_round_the_photos_tone(self):
        x, y = np.meshgrid(np.arange(-4, 8, .0125), np.arange(-6, 6, .0125), indexing='ij')
        sand, pale, dark = wear.cover(x, y, BOX)
        grass = sand < .05
        albedo = wear.grass_albedo(pale, dark)[grass]
        for channel, (mean, tone) in enumerate(zip(albedo.mean(0), wear.GRASS)):
            self.assertLess(mean / tone, 1.6 if channel == 2 else 1.25)
            self.assertGreater(mean / tone, .9)
        self.assertGreater(pale[grass].max(), .4)
        self.assertGreater(dark[grass].max(), .4)
        # The sand fades into pale turf rather than stopping at a line.
        beside = grass & (sand > .005)
        self.assertGreater(pale[beside].mean(), 1.5 * pale[grass].mean())

    def test_the_scans_add_grain_without_moving_the_tones(self):
        x, y = np.meshgrid(np.arange(-4, 8, .02), np.arange(-6, 6, .02), indexing='ij')
        flat, grain = (wear.albedo(x, y, BOX, self.scans(x.shape, spread)) for spread in (0, 1))
        self.assertAlmostEqual(grain.mean() / flat.mean(), 1, delta=.06)
        step = [np.abs(np.diff(image.mean(-1), axis=0)).mean() for image in (flat, grain)]
        self.assertGreater(step[1], 1.5 * step[0])


if __name__ == '__main__':
    unittest.main()
