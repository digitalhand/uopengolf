# SPDX-License-Identifier: MIT
import struct
import tempfile
import unittest
from pathlib import Path

import numpy as np
from turf_mask import CHANNELS, decode, field_bounds, field_channels, main, nearby_segments, polygon_fields, write_field

SPEC = {'default_surface': 'ROUGH', 'regions': [
    {'surface': 'FAIRWAY', 'outline': [(0, 0), (10, 0), (10, 4), (0, 4)]},
    {'surface': 'FRINGE', 'outline': [(6, 1), (9, 1), (9, 3), (6, 3)]},
    {'surface': 'GREEN', 'outline': [(6.5, 1.5), (8.5, 1.5), (8.5, 2.5), (6.5, 2.5)]},
    {'surface': 'SAND', 'outline': [(2, 6), (4, 6), (4, 8), (2, 8)]}]}


# Concave and curved outlines with many short segments, a repeated vertex (a zero-length segment), horizontal edges,
# overlapping fairways and a region reaching past the bounds: the cases tile culling must keep exact.
CIRCLE = [(20 + 3 * np.cos(a), 5 + 3 * np.sin(a)) for a in np.linspace(0, 2 * np.pi, 97)[:-1]]
DETAILED = {'default_surface': 'ROUGH', 'regions': [
    {'surface': 'FAIRWAY', 'outline': [(0, 0), (10, 0), (10, 4), (4, 4), (4, 4), (4, 9), (0, 9)]},
    {'surface': 'FAIRWAY', 'outline': [(8, 2), (30, 2), (30, 3.5), (8, 3.5)]},
    {'surface': 'FRINGE', 'outline': CIRCLE},
    {'surface': 'GREEN', 'outline': [(18, 4), (22, 4), (22, 6), (18, 6)]},
    {'surface': 'SAND', 'outline': [(1, 6), (3.5, 6), (3.5, 12), (1, 12)]}]}


def full_bake(spec, bounds, width, height):
    """The bake before tile culling (2026-12-01): every segment of every region measured at every texel."""
    (x0, y0), (x1, y1) = bounds
    x = x0 + (np.arange(width)[None, :] + 0.5) * (x1 - x0) / width
    y = y0 + (np.arange(height)[:, None] + 0.5) * (y1 - y0) / height
    result = np.empty((height, width, 4), dtype=np.uint8)
    for channel, (surface, limit) in enumerate(CHANNELS):
        signed = np.full((height, width), np.inf)
        for region in spec['regions']:
            if region['surface'] == surface:
                inside, edge = polygon_fields(region['outline'], x, y)
                signed = np.minimum(signed, np.where(inside, -edge, edge))
        result[:, :, channel] = np.rint(np.clip(.5 + signed / (2 * limit), 0, 1) * 255).astype(np.uint8)
    return result


def sample(spec, data, bounds, point):
    """Nearest texel's decoded distances at a point in metres."""
    (x0, y0), (x1, y1) = bounds
    column = int((point[0] - x0) / (x1 - x0) * data.shape[1])
    row = int((point[1] - y0) / (y1 - y0) * data.shape[0])
    return decode(data[row, column])


class PolygonFieldTest(unittest.TestCase):
    def test_concave_polygon_and_edges(self):
        polygon = [(0, 0), (3, 0), (3, 1), (1, 1), (1, 3), (0, 3)]
        inside, distance = polygon_fields(polygon, np.array([0, .5, 2]), np.array([1, 2, 2]))
        self.assertEqual(inside.tolist(), [True, True, False])
        self.assertAlmostEqual(distance[-1], 1)


class NearbySegmentTest(unittest.TestCase):
    def test_keeps_exactly_the_segments_whose_box_reaches_the_tile(self):
        points = [(0, 0), (10, 0), (10, 10), (0, 10)]
        # Tile of texel centres from (12, 4) to (14, 6): only the right edge is within 2.5 m.
        self.assertEqual(nearby_segments(points, ((12, 4), (14, 6)), 2.5).tolist(), [1])
        self.assertEqual(nearby_segments(points, ((12.5, 4), (14, 6)), 2.5).tolist(), [1])
        self.assertEqual(nearby_segments(points, ((12.51, 4), (14, 6)), 2.5).tolist(), [])
        self.assertEqual(sorted(nearby_segments(points, ((-1, -1), (11, 11)), 0).tolist()), [0, 1, 2, 3])


class CourseFieldTest(unittest.TestCase):
    def setUp(self):
        self.bounds = field_bounds(SPEC, margin=2)
        self.data = field_channels(SPEC, self.bounds, 400, 240)

    def test_bounds_cover_every_play_region_including_sand(self):
        (x0, y0), (x1, y1) = self.bounds
        self.assertEqual((x0, y0, x1, y1), (-2, -2, 12, 10))

    def test_signed_distances_decode_inside_and_out(self):
        expected = {(5, 2): {'FAIRWAY': -2}, (5, 5): {'FAIRWAY': 1}, (7.5, 2): {'GREEN': -.5, 'FRINGE': -1},
                    (3, 7): {'SAND': -1}, (3, 5.5): {'SAND': .5}}
        for point, distances in expected.items():
            decoded = sample(SPEC, self.data, self.bounds, point)
            for surface, distance in distances.items():
                # Nearest-texel lookup and 8-bit steps: within a texel plus one step.
                self.assertAlmostEqual(decoded[surface], distance, delta=.06, msg=(point, surface))

    def test_far_points_clamp_to_each_channel_range(self):
        decoded = sample(SPEC, self.data, self.bounds, (11.9, 9.9))
        for surface, limit in CHANNELS:
            self.assertAlmostEqual(decoded[surface], limit, delta=.02)

    def test_edges_cross_zero_between_neighbouring_texels(self):
        row = self.data[80, :, 0].astype(int)  # y = 2.025 m, across the fairway
        signs = np.sign(row - 127.5)
        self.assertEqual(int(np.count_nonzero(np.diff(signs))), 2)

    def test_repeatable(self):
        self.assertTrue(np.array_equal(self.data, field_channels(SPEC, self.bounds, 400, 240)))

    def test_tile_culling_keeps_every_texel_of_the_full_bake(self):
        for spec, margin, size in ((SPEC, 2, (400, 240)), (DETAILED, 1.5, (333, 177)), (DETAILED, -.5, (64, 64)),
                                   (DETAILED, 3, (1000, 431))):
            bounds = field_bounds(spec, margin=margin)
            self.assertTrue(np.array_equal(field_channels(spec, bounds, *size), full_bake(spec, bounds, *size)),
                            msg=(margin, size))

    def test_a_rough_drawn_over_a_fairway_is_cut_out_of_it(self):
        spec = {'default_surface': 'ROUGH', 'regions': [{'surface': 'FAIRWAY', 'outline': [(0, 0), (30, 0), (30, 20), (0, 20)]}],
                'cuts': [{'surface': 'FAIRWAY', 'outline': [(10, 5), (20, 5), (20, 15), (10, 15)]}]}
        bounds = field_bounds(spec)
        data = field_channels(spec, bounds, 512, 512)
        for point, expected in (((15, 10), 2.5), ((11, 10), 1.0), ((9, 10), -1.0), ((4, 10), -2.5), ((-1, 10), 1.0)):
            self.assertAlmostEqual(sample(spec, data, bounds, point)['FAIRWAY'], expected, delta=.08, msg=str(point))

    def test_rejects_regions_that_break_layer_order(self):
        reordered = {'default_surface': 'ROUGH', 'regions': [SPEC['regions'][2], SPEC['regions'][0]]}
        with self.assertRaises(ValueError):
            field_channels(reordered, field_bounds(reordered), 64, 64)

    def test_writes_a_top_left_bgra_targa_and_its_decode_sidecar(self):
        with tempfile.TemporaryDirectory() as folder:
            target = Path(folder) / 'field.tga'
            info = write_field(SPEC, target, 64, 32)
            header = target.read_bytes()[:18]
            self.assertEqual(struct.unpack('<HHB', header[12:17]), (64, 32, 32))
            self.assertEqual(header[17], 0x28)
            self.assertEqual(len(target.read_bytes()), 18 + 64 * 32 * 4)
            self.assertEqual([c[0] for c in info['channels']], [c[0] for c in CHANNELS])
            self.assertEqual(info, __import__('json').loads(target.with_suffix('.json').read_text()))


    def test_command_line_bakes_a_course_sized_field(self):
        with tempfile.TemporaryDirectory() as folder:
            definition, target = Path(folder) / 'course-field.json', Path(folder) / 'field.tga'
            definition.write_text(__import__('json').dumps(SPEC))
            main([str(definition), str(target), '--size', '96', '80'])
            self.assertEqual(struct.unpack('<HH', target.read_bytes()[12:16]), (96, 80))
            main([str(definition), str(target)])
            self.assertEqual(struct.unpack('<HH', target.read_bytes()[12:16]), (4096, 1024))


if __name__ == '__main__':
    unittest.main()
