# SPDX-License-Identifier: MIT
"""Training's spline boundaries as faces: the standard collar and first cut, overlap priority, exact shared edges,
several boundaries of one kind, tee boxes, the changed areas and rejected outlines."""
import unittest
from types import SimpleNamespace

from shapely import affinity
from shapely.geometry import Point, Polygon, box

from training_spline_layout import STANDARD, layout
from training_shore import mown_bank_outlines
from training_turf import FIRST_CUT_WIDTH_M

DETAIL = [-20, -12, 20, 12]
TEMPLATES = [{'name': name, 'surface': surface} for name, surface in
             (('Fairway', 'FAIRWAY'), ('Fringe', 'FRINGE'), ('Green', 'GREEN'), ('Bunker', 'SAND'), ('GreensideBunker', 'SAND'))]


def ring(shape):
    return list(shape.exterior.coords)[:-1]


def faces_of(result, kind):
    return [Polygon(f['loops'][0], f['loops'][1:]) for f in result['faces'] if f['kind'] == kind]


def area_of(result, kind):
    return sum(p.area for p in faces_of(result, kind))


def region(result, name):
    return Polygon(next(r['outline'] for r in result['regions'] if r['name'] == name))


def regions_named(result, base):
    return [r['name'] for r in result['regions'] if r['base'] == base]


class TrainingSplineLayoutTest(unittest.TestCase):
    def setUp(self):
        self.shapes = {'Fairway': [box(-12, -3, 0, 3)], 'Green': [Point(5, 0).buffer(3, 32)],
                       'Bunker': [box(-6, 5, -3, 8)], 'GreensideBunker': [box(3, 6, 8, 9)]}

    def data(self, previous=None):
        boundaries = [{'name': name, 'label': f'Boundary_{name}{i + 1 if i else ""}', 'points': ring(shape)}
                      for name, shapes in self.shapes.items() for i, shape in enumerate(shapes)]
        return {'tee': [-15, -2, -13, 2], 'detail': DETAIL, 'boundaries': boundaries, 'regions': TEMPLATES,
                'default_surface': 'ROUGH', 'previous': previous}

    def test_standard_collar_and_fairway_gap(self):
        result = layout(self.data())
        collar, green = region(result, 'Fringe'), region(result, 'Green')
        # The ring is 2 m wide away from sand, and narrows to keep 1.5 m from the greenside bunker.
        self.assertAlmostEqual(collar.bounds[1], -3 - STANDARD['FRINGE_WIDTH_M'], delta=.02)
        self.assertAlmostEqual(collar.distance(self.shapes['GreensideBunker'][0]), STANDARD['FRINGE_CLEARANCE_M'], delta=.02)
        self.assertTrue(green.within(collar.buffer(1e-6)))
        self.assertAlmostEqual(region(result, 'Fairway').distance(collar), STANDARD['FAIRWAY_FRINGE_GAP_M'], delta=.02)
        self.assertEqual(result, layout(self.data()))

    def test_first_cut_rings_the_fairway_and_fills_the_approach(self):
        result = layout(self.data())
        fairway = region(result, 'Fairway')
        cut = faces_of(result, 'first_cut')
        self.assertTrue(cut)
        # Across the fairway's side, first cut runs FIRST_CUT_WIDTH_M out, then rough.
        for distance, kind in ((FIRST_CUT_WIDTH_M - .05, 'first_cut'), (FIRST_CUT_WIDTH_M + .05, 'rough')):
            here = Point(-6, 3 + distance)
            self.assertTrue(any(f.contains(here) for f in faces_of(result, kind)), (distance, kind))
        # The approach strip between fairway and collar is first cut, not rough. On the centre line the collar starts at
        # x = 0 (green edge 2 m in) and the fairway stops FAIRWAY_FRINGE_GAP_M short of it.
        self.assertAlmostEqual(fairway.intersection(box(-20, -.01, 20, .01)).bounds[2], -STANDARD['FAIRWAY_FRINGE_GAP_M'], delta=.02)
        gap = Point(-STANDARD['FAIRWAY_FRINGE_GAP_M'] / 2, 0)
        self.assertTrue(any(f.contains(gap) for f in cut))
        self.assertEqual(len(result['rings']['FirstCut']), 1)
        self.assertEqual(len(result['rings']['Collar']), 1)

    def test_water_gets_a_mown_bank_and_stays_rough(self):
        pond = Point(14, -7).buffer(2, 32)
        data = self.data()
        data['water'] = [ring(pond)]
        result = layout(data)
        cut, rough = faces_of(result, 'first_cut'), faces_of(result, 'rough')
        # From the water's edge out: first cut for POND_CUT_WIDTH_M (= the first cut's width), then rough.
        for distance, faces in ((-.05, rough), (.05, cut), (FIRST_CUT_WIDTH_M - .05, cut), (FIRST_CUT_WIDTH_M + .05, rough)):
            here = Point(14 + 2 + distance, -7)
            self.assertTrue(any(f.contains(here) for f in faces), distance)
        self.assertTrue(any(f.contains(Point(14, -7)) for f in rough))
        # It is not a standard ring with a spline of its own, and the turf field's outlines are unchanged.
        self.assertEqual(len(result['rings']['FirstCut']), 1)
        self.assertEqual(result['spec'], layout(self.data())['spec'])

    def test_natural_bank_keeps_adjacent_turf_when_another_pond_has_a_mown_ring(self):
        def bed(x, natural):
            return SimpleNamespace(natural_bank=natural,
                                   outline_m=[Point(p) for p in ring(Point(x, -7).buffer(2))])

        data = self.data()
        beds = [bed(14, False), bed(-10, True)]
        data['water'] = mown_bank_outlines(beds)
        result = layout(data)
        self.assertTrue(any(f.contains(Point(16.1, -7)) for f in faces_of(result, 'first_cut')))
        self.assertTrue(any(f.contains(Point(-7.9, -7)) for f in faces_of(result, 'rough')))
        # A rebuild reads the saved style again and leaves the same faces in place.
        data['previous'] = result['faces']
        self.assertEqual(layout(data)['changed'], [])

    def test_faces_tile_the_detailed_area_with_shared_points(self):
        result = layout(self.data())
        faces = [Polygon(f['loops'][0], f['loops'][1:]) for f in result['faces']]
        self.assertAlmostEqual(sum(f.area for f in faces), box(*DETAIL).area, places=6)
        for i, a in enumerate(faces):
            for b in faces[i + 1:]:
                self.assertLess(a.intersection(b).area, 1e-9)
        # Every point of a face that lies on another face's edge is one of that face's points too, so the meshes meet
        # vertex for vertex.
        points = [{tuple(p) for loop in f['loops'] for p in loop} for f in result['faces']]
        for i, a in enumerate(faces):
            for j, b in enumerate(faces):
                if i != j:
                    for p in points[i]:
                        if b.boundary.distance(Point(p)) < 1e-9:
                            self.assertIn(p, points[j], (result['faces'][i]['kind'], result['faces'][j]['kind'], p))

    def test_outer_loops_run_anticlockwise_and_holes_clockwise(self):
        for face in layout(self.data())['faces']:
            self.assertTrue(Polygon(face['loops'][0]).exterior.is_ccw)
            for hole in face['loops'][1:]:
                self.assertFalse(Polygon(hole).exterior.is_ccw)

    def test_overlap_goes_to_the_higher_kind(self):
        # A bunker drawn into the fairway takes its ground; the fairway keeps GAP_M clear of it, which is first cut.
        self.shapes['Bunker'] = [box(-8, -1, -6, 1)]
        result = layout(self.data())
        self.assertAlmostEqual(area_of(result, 'bunker_fairway'), 4, places=6)
        self.assertTrue(any(f.contains(Point(-5.75, 0)) for f in faces_of(result, 'first_cut')))
        self.assertTrue(any(f.contains(Point(-5.25, 0)) for f in faces_of(result, 'fairway')))

    def test_moved_and_scaled_fairway_keeps_a_valid_first_cut(self):
        fairway = affinity.scale(affinity.translate(box(-12, -3, 0, 3), 0, 1.5), 1.2, 1.4)
        self.shapes['Fairway'] = [fairway]
        result = layout(self.data())
        self.assertGreater(area_of(result, 'first_cut'), 0)
        self.assertAlmostEqual(region(result, 'Fairway').bounds[3], fairway.bounds[3], places=6)
        self.assertTrue(any(f.contains(Point(-9, fairway.bounds[3] + FIRST_CUT_WIDTH_M - .05)) for f in faces_of(result, 'first_cut')))

    def test_hand_drawn_collar_is_kept(self):
        hand = Point(5, 0).buffer(4.5, 32)
        self.shapes['Collar'] = [hand]
        result = layout(self.data())
        self.assertEqual(result['rings']['Collar'], [])
        self.assertAlmostEqual(region(result, 'Fringe').area, hand.difference(self.shapes['GreensideBunker'][0]).area, delta=.01)

    def test_derived_rings_fit_their_outline(self):
        result = layout(self.data())
        for name in ('Collar', 'FirstCut'):
            for found in result['rings'][name]:
                self.assertGreaterEqual(len(found['handles']), 4)
                self.assertTrue(all(len(h) == 3 for h in found['handles']))
                self.assertEqual(len(found['center']), 2)

    def test_crossed_bunker_names_the_invalid_outline(self):
        self.shapes['Bunker'] = [Polygon([(1, 2), (3, 4), (1, 4), (3, 2)])]
        data = self.data()
        data['boundaries'][-2]['points'] = [(1, 2), (3, 4), (1, 4), (3, 2)]
        with self.assertRaisesRegex(ValueError, 'Boundary_Bunker: invalid outline'):
            layout(data)

    def test_duplicated_bunker_adds_a_second_region(self):
        self.shapes['Bunker'].append(box(-10, -10, -7, -7))
        result = layout(self.data())
        self.assertEqual(regions_named(result, 'Bunker'), ['Bunker', 'Bunker2'])
        self.assertAlmostEqual(area_of(result, 'bunker_fairway'), 9 + 9, places=6)
        self.assertEqual(len(result['spec']['regions']), len(result['regions']))
        self.assertEqual([r['surface'] for r in result['spec']['regions']].count('SAND'), 3)

    def test_overlapping_duplicates_join(self):
        self.shapes['Fairway'].append(box(-14, -2, -8, 2))
        result = layout(self.data())
        self.assertEqual(regions_named(result, 'Fairway'), ['Fairway'])
        self.assertEqual(len(result['rings']['FirstCut']), 1)

    def test_second_green_gets_its_own_collar(self):
        self.shapes['Green'].append(Point(14, -7).buffer(2, 32))
        result = layout(self.data())
        self.assertEqual(len(result['rings']['Collar']), 2)
        self.assertEqual(regions_named(result, 'Green'), ['Green', 'Green2'])
        self.assertEqual(len(regions_named(result, 'Fringe')), 2)
        far = [found for found in result['rings']['Collar'] if found['center'][0] > 10]
        self.assertEqual(len(far), 1)

    def test_separate_fairways_get_separate_first_cuts(self):
        self.shapes['Fairway'].append(box(-18, 8, -12, 11))
        result = layout(self.data())
        self.assertEqual(len(result['rings']['FirstCut']), 2)
        self.assertEqual(regions_named(result, 'Fairway'), ['Fairway', 'Fairway2'])

    def test_tee_box_is_its_own_kind_and_keeps_the_collar_clear(self):
        self.shapes['TeeBox'] = [box(-17, -1.5, -14, 1.5)]
        result = layout(self.data())
        self.assertAlmostEqual(area_of(result, 'teebox'), 9, places=6)
        self.assertFalse([r for r in result['regions'] if r['base'] == 'TeeBox'])
        # Near the green, a tee keeps the collar FRINGE_CLEARANCE_M away.
        self.shapes['TeeBox'] = [box(10, -1, 12, 1)]
        result = layout(self.data())
        self.assertAlmostEqual(region(result, 'Fringe').distance(self.shapes['TeeBox'][0]), STANDARD['FRINGE_CLEARANCE_M'], delta=.02)

    def test_tee_box_over_the_fairway_wins(self):
        self.shapes['TeeBox'] = [box(-11, -1, -9, 1)]
        result = layout(self.data())
        self.assertAlmostEqual(area_of(result, 'teebox'), 4, places=6)
        self.assertFalse(any(f.contains(Point(-10, 0)) for f in faces_of(result, 'fairway')))

    def test_other_regions_and_earlier_pieces(self):
        # A region the boundaries do not draw keeps its outline and place. A kind's pieces go where it first appears,
        # here a piece left from an earlier build.
        data = self.data()
        data['regions'] = TEMPLATES[:2] + [{'name': 'Bunker2', 'surface': 'SAND', 'outline': [(0, 0), (1, 0), (1, 1)]},
                                           {'name': 'Tee', 'surface': 'FAIRWAY', 'outline': [(-15, -2), (-13, -2), (-13, 2)]}] + TEMPLATES[2:]
        result = layout(data)
        self.assertEqual([r['name'] for r in result['regions']], ['Fairway', 'Fringe', 'Bunker', 'Tee', 'Green', 'GreensideBunker'])
        self.assertEqual(result['regions'][3]['outline'], [(-15, -2), (-13, -2), (-13, 2)])
        self.assertEqual([r['surface'] for r in result['spec']['regions']], ['FAIRWAY', 'FRINGE', 'SAND', 'FAIRWAY', 'GREEN', 'SAND'])

    def test_every_drawn_kind_is_required(self):
        del self.shapes['GreensideBunker']
        with self.assertRaisesRegex(ValueError, 'at least one GreensideBunker boundary'):
            layout(self.data())

    def test_changed_boxes_cover_only_the_edit(self):
        before = layout(self.data())
        self.assertIsNone(before['changed'])
        self.assertEqual(layout(self.data(before['faces']))['changed'], [])
        self.shapes['Bunker'] = [affinity.translate(self.shapes['Bunker'][0], -1, 0)]
        after = layout(self.data(before['faces']))
        self.assertTrue(after['changed'])
        moved = box(-7, 5, -3, 8)
        for found in after['changed']:
            self.assertTrue(box(*found).intersects(moved.buffer(STANDARD['GAP_M'] + FIRST_CUT_WIDTH_M + .1)), found)


if __name__ == '__main__':
    unittest.main()
