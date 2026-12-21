# SPDX-License-Identifier: MIT
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

try:
    import numpy as np
    from osgeo import gdal, osr
except ImportError:
    gdal = None

if gdal:
    from ground_grid import GroundGrid
    from ground_levelling import ground_levelled, level

OUTLINE = [[-16, -8], [16, -8], [16, 8], [-16, 8]]


def steep(spacing=1.5, size=81):
    """A bank falling 12 % north with a 0.1 m swell across it, over -60..60 m, in GroundGrid's order."""
    axis = (np.arange(size) - size // 2) * spacing
    x, y = np.meshgrid(axis, -axis)
    return GroundGrid(-0.12 * y + 0.1 * np.sin(x / 5), float(axis[0]), float(-axis[0]), spacing)


def slopes(ground, outline=OUTLINE, step=2):
    xs, ys = zip(*outline)
    return [ground.slope(x, y) for x in range(min(xs) + 1, max(xs), step) for y in range(min(ys) + 1, max(ys), step)]


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class LevelTests(unittest.TestCase):
    def setUp(self):
        self.before = steep()
        samples = level(self.before.samples, self.before.first_x, self.before.first_y, self.before.spacing, OUTLINE,
                        slope=0.0175, apron_m=2.5, blend_m=6.0)
        self.after = GroundGrid(samples, self.before.first_x, self.before.first_y, self.before.spacing)

    def test_the_median_slope_inside_becomes_the_one_asked_for(self):
        self.assertGreater(float(np.median(slopes(self.before))), 0.11)
        self.assertAlmostEqual(float(np.median(slopes(self.after))), 0.0175, delta=0.001)

    def test_it_still_falls_the_way_the_ground_does_at_the_same_mean_height(self):
        self.assertLess(self.after.height(0, 6), self.after.height(0, -6))
        self.assertAlmostEqual(self.after.height(0, 0), self.before.height(0, 0), delta=0.05)

    def test_the_ground_beyond_the_blend_is_untouched(self):
        for point in ((0, 18), (0, -18), (27, 0), (-40, 30)):  # Heights read from samples all past the blend.
            self.assertEqual(self.after.height(*point), self.before.height(*point))

    def test_the_bank_round_it_has_no_step(self):
        # 0.8 m to make up over 6 m: no steeper than the bank was, plus twice the mean rise of the blend.
        rows = [self.after.slope(0, y) for y in np.arange(-20, 20, 0.5)]
        self.assertLess(max(rows), 0.12 + 2 * (0.12 * 10.5) / 6.0)

    def test_ground_flatter_than_asked_for_is_left_alone(self):
        flat = np.zeros((41, 41))
        result = level(flat, -30, 30, 1.5, OUTLINE, slope=0.0175, apron_m=2.5, blend_m=6.0)
        self.assertTrue(np.array_equal(result, flat))

    def test_an_outline_off_the_survey_is_refused(self):
        with self.assertRaisesRegex(ValueError, "survey"):
            level(self.before.samples, self.before.first_x, self.before.first_y, 1.5,
                  [[500, 500], [520, 500], [520, 520]], slope=0.0175, apron_m=2.5, blend_m=6.0)

    def test_a_survey_file_is_levelled_in_place_in_course_metres(self):
        with TemporaryDirectory() as folder:
            path = Path(folder) / "ground.tif"
            size, spacing, origin = 81, 1.5, [1000, 2000, 45]
            raster = gdal.GetDriverByName("GTiff").Create(str(path), size, size, 1, gdal.GDT_Float32)
            raster.SetGeoTransform((1000 - 60.75, spacing, 0, 2000 + 60.75, 0, -spacing))
            crs = osr.SpatialReference()
            crs.ImportFromEPSG(26910)
            raster.SetProjection(crs.ExportToWkt())
            raster.GetRasterBand(1).WriteArray((steep().samples + 45).astype(np.float32))
            raster.FlushCache()
            raster = None
            report = ground_levelled(path, origin, [{"id": "way/-7", "outline_m": OUTLINE, "slope": 0.0175, "apron_m": 2.5,
                                                     "blend_m": 6.0}])
            ground = GroundGrid.open(path, origin)
            self.assertAlmostEqual(float(np.median(slopes(ground))), 0.0175, delta=0.001)
            self.assertAlmostEqual(ground.height(40, 40), steep().height(40, 40), places=3)
        self.assertEqual([r["id"] for r in report], ["way/-7"])
        self.assertGreater(report[0]["slope_before"], 0.11)
        self.assertLess(report[0]["slope_after"], 0.02)
        self.assertGreater(report[0]["most_moved_m"], 0.5)


if __name__ == "__main__":
    unittest.main()
