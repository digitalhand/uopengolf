# SPDX-License-Identifier: MIT
"""Tests for water_trace.py. Run from this folder: PYTHONPATH=<project>/Saved/TrainingSplinePython python -m unittest
test_water_trace (the polygon cuts need shapely, as training_spline_layout.py does)."""
import math
import struct
import tempfile
import unittest
import zlib
from pathlib import Path

import numpy as np

import water_trace as w

try:
    import shapely  # noqa: F401
    HAVE_SHAPELY = True
except ImportError:
    HAVE_SHAPELY = False


def circle(radius, count=360, centre=(0.0, 0.0), bump=None):
    """A ring of count points, anticlockwise; bump (from_deg, to_deg, extra) pushes an arc out by extra, eased."""
    points = []
    for k in range(count):
        a = 2 * math.pi * k / count
        r = radius
        if bump:
            start, end, extra = bump
            deg = math.degrees(a)
            if start <= deg <= end:
                r += extra * math.sin(math.pi * (deg - start) / (end - start))
        points.append((centre[0] + r * math.cos(a), centre[1] + r * math.sin(a)))
    return np.array(points)


def png_with_filter(image, kind):
    """An RGB PNG whose every row uses filter kind (0-4)."""
    height, width, _ = image.shape
    rows, previous = [], np.zeros(width * 3, int)
    for y in range(height):
        row = image[y].reshape(-1).astype(int)
        left = np.concatenate([[0, 0, 0], row[:-3]])
        up_left = np.concatenate([[0, 0, 0], previous[:-3]])
        if kind == 0:
            body = row
        elif kind == 1:
            body = row - left
        elif kind == 2:
            body = row - previous
        elif kind == 3:
            body = row - (left + previous) // 2
        else:
            p = left + previous - up_left
            pa, pb, pc = abs(p - left), abs(p - previous), abs(p - up_left)
            predictor = np.where((pa <= pb) & (pa <= pc), left, np.where(pb <= pc, previous, up_left))
            body = row - predictor
        rows.append(bytes([kind]) + bytes((body & 0xFF).astype(np.uint8)))
        previous = row

    def chunk(name, data):
        return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data) & 0xFFFFFFFF)

    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b''))


class PngTest(unittest.TestCase):
    def setUp(self):
        rng = np.random.default_rng(3)
        self.image = rng.integers(0, 256, (7, 9, 3), dtype=np.uint8)
        self.folder = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.folder.cleanup()

    def test_every_filter_reads_back(self):
        for kind in range(5):
            path = Path(self.folder.name) / f'f{kind}.png'
            path.write_bytes(png_with_filter(self.image, kind))
            np.testing.assert_array_equal(w.read_png(path), self.image, err_msg=f'filter {kind}')

    def test_written_png_reads_back(self):
        path = Path(self.folder.name) / 'out.png'
        w.write_png(path, self.image)
        np.testing.assert_array_equal(w.read_png(path), self.image)


class TraceTest(unittest.TestCase):
    def test_a_red_ring_is_traced_along_its_stroke(self):
        image = np.full((300, 300, 3), 40, np.uint8)
        yy, xx = np.mgrid[0:300, 0:300]
        r = np.hypot(xx - 150, yy - 150)
        image[(r > 98.5) & (r < 101.5)] = (230, 20, 20)
        ring, width = w.traced_line(image)
        radii = np.linalg.norm(ring - (150, 150), axis=1)
        self.assertAlmostEqual(float(np.median(radii)), 100.0, delta=1.0)
        self.assertLess(float(radii.max() - radii.min()), 2.5)
        self.assertAlmostEqual(width, 3.0, delta=1.0)

    def test_no_red_line_is_refused(self):
        with self.assertRaises(ValueError):
            w.traced_line(np.full((50, 50, 3), 90, np.uint8))


class FitTest(unittest.TestCase):
    def test_a_mirrored_similarity_is_recovered(self):
        rng = np.random.default_rng(1)
        source = rng.uniform(0, 500, (12, 2))
        a = math.radians(28)
        truth = np.array([[0.37 * math.cos(a), 0.37 * math.sin(a), -120.0],
                          [0.37 * math.sin(a), -0.37 * math.cos(a), 40.0], [0, 0, 1]])
        found = w.similarity(source, w.apply(truth, source), mirror=True)
        np.testing.assert_allclose(found, truth, atol=1e-9)

    def test_a_homography_is_recovered(self):
        rng = np.random.default_rng(2)
        source = rng.uniform(0, 800, (20, 2))
        truth = np.array([[0.4, 0.1, -50.0], [-0.05, -0.38, 30.0], [1e-5, 2e-5, 1.0]])
        found = w.homography(source, w.apply(truth, source))
        np.testing.assert_allclose(w.apply(found, source), w.apply(truth, source), atol=1e-6)

    def test_fitting_the_trace_on_its_outline_finds_the_view(self):
        # The image is the outline seen from a view turned 28 degrees, mirrored (image y runs down), at 0.4 m/px.
        outline = circle(60, bump=(10, 80, 25))
        a = math.radians(28)
        to_m = np.array([[0.4 * math.cos(a), 0.4 * math.sin(a), 5.0], [0.4 * math.sin(a), -0.4 * math.cos(a), -7.0], [0, 0, 1]])
        trace_px = w.apply(np.linalg.inv(to_m), outline)
        matrix, gaps = w.fit(trace_px, outline, w.initial_fit(trace_px, outline, -28), [])
        self.assertLess(float(np.median(gaps)), 0.05)
        np.testing.assert_allclose(w.apply(matrix, trace_px), outline, atol=0.05)


class StretchTest(unittest.TestCase):
    def setUp(self):
        self.outline = circle(50)
        self.trace = circle(50, count=720, bump=(30, 70, 6))

    def test_only_the_marked_stretch_moves(self):
        seed = np.array([50 * math.cos(math.radians(50)), 50 * math.sin(math.radians(50))])
        moved, reports = w.move_stretches(self.outline, self.trace, [seed])
        self.assertTrue(reports[0]['moved'])
        self.assertEqual(reports[0]['direction'], 'out')
        self.assertAlmostEqual(reports[0]['moved_max_m'], 6.0, delta=0.3)
        kept = {tuple(p) for p in moved}
        untouched = [p for k, p in enumerate(self.outline) if not 25 <= k <= 75]
        self.assertTrue(all(tuple(p) in kept for p in untouched))
        self.assertGreater(abs(w.area(moved)), abs(w.area(self.outline)))
        # Inside the stretch, the shore is on the trace.
        middle = moved[np.argmax(np.linalg.norm(moved, axis=1))]
        self.assertAlmostEqual(float(np.linalg.norm(middle)), 56.0, delta=0.3)

    def test_a_seed_where_the_outline_is_on_the_trace_moves_nothing(self):
        moved, reports = w.move_stretches(self.outline, self.trace, [np.array([-50.0, 0.0])])
        self.assertFalse(reports[0]['moved'])
        np.testing.assert_array_equal(moved, self.outline)

    def test_two_seeds_in_one_stretch_move_it_once(self):
        seeds = [np.array([50 * math.cos(math.radians(d)), 50 * math.sin(math.radians(d))]) for d in (40, 60)]
        moved, reports = w.move_stretches(self.outline, self.trace, seeds)
        self.assertEqual(reports[1].get('same_as_seed'), 0)
        single, _ = w.move_stretches(self.outline, self.trace, seeds[:1])
        np.testing.assert_array_equal(moved, single)


@unittest.skipUnless(HAVE_SHAPELY, 'needs shapely (PYTHONPATH=Saved/TrainingSplinePython)')
class CornerTest(unittest.TestCase):
    def notched(self):
        """A circle with a sharp notch cut into it at 0 degrees, the notch's vertices marked changed."""
        ring = circle(50, count=360)
        changed = np.zeros(len(ring), bool)
        for k in (358, 359, 0, 1, 2):
            ring[k] *= 0.9 if k == 0 else 0.97
            changed[k] = True
        return ring, changed

    def test_a_sharp_corner_is_rounded_and_far_vertices_are_kept(self):
        ring, changed = self.notched()
        along, total = w._along(ring)
        self.assertGreater(max(w._turn(ring, along, total, k) for k in range(len(ring))), w.CORNER_DEG)
        smooth, _, rounded = w.round_corners(ring, changed)
        self.assertGreater(rounded, 0)
        along, total = w._along(smooth)
        self.assertLessEqual(max(w._turn(smooth, along, total, k) for k in range(len(smooth))), w.CORNER_DEG)
        kept = {tuple(p) for p in smooth}
        far = [p for k, p in enumerate(ring) if 20 <= k <= 340]
        self.assertTrue(all(tuple(p) in kept for p in far))
        from shapely.geometry import Polygon
        self.assertTrue(Polygon(smooth).is_valid)

    def test_rounding_never_floods_a_dry_area(self):
        from shapely.geometry import Point
        ring, changed = self.notched()
        # A green just outside the notch: a fillet that cut across the notch would flood it.
        dry = Point(46.0, 0.0).buffer(1.5)
        smooth, _, _ = w.round_corners(ring, changed, dry)
        from shapely.geometry import Polygon
        self.assertLessEqual(Polygon(smooth).intersection(dry).area, Polygon(ring).intersection(dry).area + 0.01)

    def test_the_teeing_ground_round_a_tee_box_is_dry(self):
        tee = [[0, 0], [2, 0], [2, 4], [0, 4]]
        ground = [[-3, -3], [5, -3], [5, 7], [-3, 7]]
        layout = {'regions': [{'id': 'way/1', 'surface': 'fairway', 'outline_m': ground},
                              {'id': 'tee/1', 'surface': 'tee', 'outline_m': tee},
                              {'id': 'way/2', 'surface': 'fairway', 'outline_m': [[20, 0], [30, 0], [30, 9]]}]}
        self.assertEqual([r['id'] for r in w.dry_regions(layout)], ['way/1', 'tee/1'])


@unittest.skipUnless(HAVE_SHAPELY, 'needs shapely (PYTHONPATH=Saved/TrainingSplinePython)')
class DryTest(unittest.TestCase):
    def test_moved_water_goes_round_a_tee(self):
        outline = circle(50)
        trace = circle(50, count=720, bump=(30, 70, 8))
        seed = np.array([50 * math.cos(math.radians(50)), 50 * math.sin(math.radians(50))])
        moved, _ = w.move_stretches(outline, trace, [seed])
        # A tee box straddling the new shore.
        c = 54 * np.array([math.cos(math.radians(50)), math.sin(math.radians(50))])
        tee = [[c[0] - 2, c[1] - 2], [c[0] + 2, c[1] - 2], [c[0] + 2, c[1] + 2], [c[0] - 2, c[1] + 2]]
        layout = {'regions': [{'id': 'tee/1', 'surface': 'tee', 'outline_m': tee}]}
        self.assertTrue(w.newly_covered(outline, moved, layout))
        dry, cut = w.keep_dry(outline, moved, layout)
        self.assertGreater(cut, 0)
        self.assertEqual(w.newly_covered(outline, dry, layout), [])
        # The kept shore is untouched.
        kept = {tuple(p) for p in dry}
        self.assertTrue(all(tuple(p) in kept for k, p in enumerate(outline) if not 25 <= k <= 75))

    def test_moved_water_keeps_its_margin_off_a_fringe_and_a_tee(self):
        from shapely.geometry import Polygon
        outline = circle(50)
        trace = circle(50, count=720, bump=(10, 90, 10))
        seed = np.array([50 * math.cos(math.radians(50)), 50 * math.sin(math.radians(50))])
        moved, _ = w.move_stretches(outline, trace, [seed])

        def box(degrees, radius, half):
            c = radius * np.array([math.cos(math.radians(degrees)), math.sin(math.radians(degrees))])
            return [[c[0] - half, c[1] - half], [c[0] + half, c[1] - half], [c[0] + half, c[1] + half], [c[0] - half, c[1] + half]]

        # A fringe ring's outer edge and a tee box, both just inside the new shore.
        layout = {'regions': [{'id': 'fringe/1', 'surface': 'fringe', 'outline_m': box(35, 58, 3)},
                              {'id': 'tee/1', 'surface': 'tee', 'outline_m': box(65, 58, 2)}]}
        dry, _ = w.keep_dry(outline, moved, layout)
        water = Polygon(dry)
        gaps = {r['id']: Polygon(r['outline_m']).distance(water) for r in layout['regions']}
        self.assertAlmostEqual(gaps['fringe/1'], w.DRY_MARGIN_M, delta=0.05)
        self.assertAlmostEqual(gaps['tee/1'], w.DRY_MARGIN_M, delta=0.05)


if __name__ == '__main__':
    unittest.main()
