# SPDX-License-Identifier: MIT
from pathlib import Path
from tempfile import TemporaryDirectory
import math
import unittest

try:
    from osgeo import gdal, ogr
except ImportError:
    gdal = None

if gdal:
    import numpy as np
    import prepare_course_backdrop as backdrop


def plane(rows=60, cols=80, spacing=10.0, shore_col=50.0, rise=0.5):
    """Ground rising westward from a shore at shore_col (sea level 0 east of it, recorded flat as a survey does)."""
    cols_index = np.arange(cols)[None, :].repeat(rows, axis=0)
    heights = (shore_col - cols_index) * spacing * rise / spacing
    return np.where(heights > 0, heights, 0.0).astype(float)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class SeaTests(unittest.TestCase):
    def test_open_sea_reaches_the_edge_and_inland_hollows_stay_land(self):
        heights = plane()
        heights[20:25, 10:15] = -1.0  # A hollow below sea level, far from the sea.
        sea = backdrop.open_sea(heights, 0.0)
        self.assertTrue(sea[:, 60:].all())
        self.assertFalse(sea[20:25, 10:15].any())
        self.assertFalse(sea[:, :49].any())

    def test_open_sea_follows_a_winding_channel(self):
        heights = np.full((30, 30), 10.0)
        heights[:, 29] = 0.0                    # Sea along the east edge.
        heights[5, 5:30] = 0.0                  # A channel west along row 5,
        heights[5:25, 5] = 0.0                  # south along column 5,
        heights[25, 5:20] = 0.0                 # and east again to a lagoon.
        heights[22:28, 20:24] = 0.0
        sea = backdrop.open_sea(heights, 0.0)
        self.assertTrue(sea[22:28, 20:24].all())
        self.assertFalse(sea[10, 10])

    def test_the_seabed_falls_with_distance_from_land_down_to_its_cap(self):
        heights = plane()
        carved, sea = backdrop.carve(heights, 10.0, 0.0, 0.1, 3.0)
        row = carved[30]
        self.assertTrue(np.array_equal(carved[~sea], heights[~sea]))
        offshore = row[sea[30]]
        self.assertTrue((offshore < 0).all())
        self.assertTrue((np.diff(offshore) <= 1e-9).all(), "deeper away from the shore")
        self.assertAlmostEqual(offshore[0], -1.0, places=5)  # One cell (10 m) out at 1 in 10.
        self.assertAlmostEqual(offshore.min(), -3.0, places=5)

    def test_column_steps_find_a_join(self):
        heights = np.tile(np.arange(40, dtype=float) * 0.1, (20, 1))
        heights[:, 25] += 0.6
        steps = backdrop.column_steps(heights)
        self.assertIn(steps["worst_column"], (24, 25))
        self.assertGreater(steps["worst_ratio"], 3)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class FeatherTests(unittest.TestCase):
    def test_the_coarse_ground_meets_the_survey_and_fades_back(self):
        coarse = np.full((50, 50), 10.0)
        survey = np.full((50, 50), np.nan)
        survey[20:30, 20:30] = 12.0
        joined = backdrop.feather(coarse, survey, 10.0, 100.0)
        self.assertTrue(np.allclose(joined[20:30, 20:30], 12.0))
        self.assertAlmostEqual(joined[25, 30], 10.0 + 2.0 * 0.9, places=4)  # 10 m out: 90 % of the difference.
        self.assertAlmostEqual(joined[25, 45], 10.0, places=4)
        self.assertLess(abs(joined[25, 30] - joined[25, 29]), 0.25)

    def test_open_ground_and_comparison(self):
        x, y = np.meshgrid(np.arange(10.0), np.arange(10.0))
        inside = backdrop.inside_outlines(x, y, [[(2, 2), (6, 2), (6, 6), (2, 6)]])
        self.assertEqual(int(inside.sum()), 16)
        survey = np.full((10, 10), 5.0)
        coarse = survey + 1.0
        result = backdrop.compare(survey, coarse, np.ones((10, 10), bool), inside)
        self.assertEqual(result["land"]["median_m"], 1.0)
        self.assertEqual(result["open_ground"]["cells"], 16)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class ShoreTests(unittest.TestCase):
    def test_the_land_outline_is_one_simple_ring_inside_the_zone(self):
        heights = plane(rows=100, cols=100, spacing=5.0, shore_col=60.0)
        # A headland, so the coast is not straight.
        heights[40:60, 60:70] = 2.0
        zone_min, zone_max = np.array([100.0, 50.0]), np.array([450.0, 400.0])
        outline = backdrop.land_outline(heights, 0.0, 0.0, 5.0, 0.0, zone_min, zone_max, simplify_m=1.0)
        self.assertIsNotNone(outline)
        self.assertNotEqual(outline[0], outline[-1])
        ring = ogr.Geometry(ogr.wkbLinearRing)
        for x, y in outline + outline[:1]:
            ring.AddPoint_2D(x, y)
        polygon = ogr.Geometry(ogr.wkbPolygon)
        polygon.AddGeometry(ring)
        self.assertTrue(polygon.IsValid())
        xs, ys = zip(*outline)
        self.assertGreater(min(xs), zone_min[0])
        self.assertLess(max(ys), zone_max[1])
        # The headland: land reaches past the straight coast (x 300) between y 200 and 300.
        self.assertGreater(max(xs), 320.0)
        # East-south orientation: a land point at row 10 (y 50) column 10 (x 50) is west of the coast.
        self.assertTrue(any(y < 70 for _, y in outline))

    def test_the_zone_reaches_inland_and_out_to_sea(self):
        zone_min, zone_max = backdrop.ocean_zone((1000.0, 0.0), (1.0, 0.0), 4000.0, 500.0)
        self.assertAlmostEqual(zone_min[0], 500.0)
        self.assertAlmostEqual(zone_max[0], 4500.0)
        self.assertAlmostEqual(zone_min[1], -2000.0)

    def test_the_nearest_shore(self):
        heights = plane()
        sea = backdrop.open_sea(heights, 0.0)
        point, seaward = backdrop.shore_point(heights, sea, 0.0, 0.0, 10.0, (0.0, 300.0))
        self.assertAlmostEqual(point[1], 300.0)
        self.assertAlmostEqual(point[0], 490.0)  # The last land column, 49.
        self.assertAlmostEqual(seaward[0], 1.0)


@unittest.skipUnless(gdal, "GDAL Python bindings are not installed")
class GridFileTests(unittest.TestCase):
    def test_a_grid_reads_back(self):
        samples = np.arange(12, dtype=float).reshape(3, 4) * 1.5 - 400.0  # Outside a Landscape's height range.
        with TemporaryDirectory() as scratch:
            path = Path(scratch) / "grid.oge"
            backdrop.write_grid(path, samples, -100.0, 50.0, 30.0)
            read, first_x, first_y, spacing = backdrop.read_grid(path)
        self.assertTrue(np.allclose(read, samples))
        self.assertEqual((first_x, first_y, spacing), (-100.0, 50.0, 30.0))


if __name__ == "__main__":
    unittest.main()
