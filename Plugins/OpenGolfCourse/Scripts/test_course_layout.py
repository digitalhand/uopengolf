# SPDX-License-Identifier: MIT
import math
import itertools
import unittest

try:
    from osgeo import ogr, osr
except ImportError:  # The layout tools need GDAL's Python bindings; Unreal's Python does not have them.
    ogr = None

if ogr:
    from course_layout import (_check_separate, _rough_shaped_holes, BAND_REACH_M, NO_ROUGH_NOTE, FAIRWAY_FRINGE_GAP_M, FRINGE_CLEARANCE_M, FRINGE_MIN_WIDTH_M,
                                     FRINGE_WIDTH_M, PLAY_AREA_CLEARANCE_M, PLAY_AREA_MARGIN_M, BUNKER_SEAM_M, GAP_M, ROUGH_GAP_M, TEE_WATER_CLEARANCE_M,
                                     box_tees, boxes_by_hole, choose_cup, clean_regions, make_layout, join_route,
                                     level_tees, place_tees, rings_from_ways, route_length_m, shape_with_rough,
                                     tee_colours, tee_pads)


def box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


def dense(corners):
    """corners with a point every metre between them, as mapped ways have: smoothing bows a long bare edge far out."""
    points = []
    for (ax, ay), (bx, by) in zip(corners, corners[1:] + corners[:1]):
        steps = max(1, round(math.dist((ax, ay), (bx, by))))
        points += [[ax + (bx - ax) * i / steps, ay + (by - ay) * i / steps] for i in range(steps)]
    return points


def dense_box(x0, y0, x1, y1):
    return dense(box(x0, y0, x1, y1))


def polygon(points):
    ring = ogr.Geometry(ogr.wkbLinearRing)
    for x, y in [*points, points[0]]:
        ring.AddPoint_2D(x, y)
    shape = ogr.Geometry(ogr.wkbPolygon)
    shape.AddGeometry(ring)
    return shape


def boundary_gap(a, b):
    return polygon(a["outline_m"]).Boundary().Distance(polygon(b["outline_m"]).Boundary())


def flat(_x, _y):
    return 0.0


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class RouteTests(unittest.TestCase):
    def test_sections_join_at_shared_nodes(self):
        self.assertEqual(join_route([[[2, 0], [3, 0]], [[0, 0], [1, 0], [2, 0]]]), [[0, 0], [1, 0], [2, 0], [3, 0]])

    def test_branches_need_a_designer(self):
        self.assertEqual(join_route([[[0, 0], [1, 0]], [[1, 0], [2, 0]], [[1, 0], [1, 1]]]), [])

    def test_length_follows_the_route(self):
        self.assertAlmostEqual(route_length_m([[0, 0], [3, 4], [3, 10]]), 11.0)


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class RingTests(unittest.TestCase):
    def test_outer_ways_join_into_closed_rings_in_either_direction(self):
        rings = rings_from_ways([[[0, 0], [10, 0], [10, 10]], [[0, 0], [0, 10], [10, 10]]])
        self.assertEqual(len(rings), 1)
        self.assertEqual(sorted(map(tuple, rings[0])), [(0, 0), (0, 10), (10, 0), (10, 10)])

    def test_a_single_closed_way_is_one_ring(self):
        self.assertEqual(rings_from_ways([[[0, 0], [1, 0], [0, 1], [0, 0]]]), [[[0, 0], [1, 0], [0, 1]]])

    def test_an_open_ring_is_dropped(self):
        self.assertEqual(rings_from_ways([[[0, 0], [1, 0], [2, 2]]]), [])


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class CleanRegionTests(unittest.TestCase):
    def regions(self, *items):
        return [{"id": f"way/{i}", "surface": surface, "outline_m": outline} for i, (surface, outline) in enumerate(items)]

    def assert_separate(self, cleaned):
        for i, a in enumerate(cleaned):
            for b in cleaned[i + 1:]:
                self.assertFalse(polygon(a["outline_m"]).Boundary().Intersects(polygon(b["outline_m"]).Boundary()), (a["id"], b["id"]))

    def by_surface(self, cleaned):
        return {r["surface"]: r for r in cleaned}

    def test_every_green_gets_a_fringe_ring_of_the_standard_width(self):
        cleaned = clean_regions(self.regions(("green", box(0, 0, 30, 20))), smooth_m=None)
        self.assertEqual([(r["surface"], r["id"]) for r in cleaned], [("fringe", "fringe/way/0"), ("green", "way/0")])
        fringe, green = cleaned
        self.assertTrue(polygon(fringe["outline_m"]).Contains(polygon(green["outline_m"])))
        self.assertAlmostEqual(boundary_gap(fringe, green), FRINGE_WIDTH_M, delta=.02)
        self.assertGreater(polygon(fringe["outline_m"]).Distance(polygon([[0, 23], [30, 23], [30, 24]])), 0)
        self.assert_separate(cleaned)

    def test_a_fairway_stops_short_of_the_fringe_as_on_training(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, -15, 100, 15)), ("green", box(90, -10, 115, 10))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fairway", "fringe", "green"])
        fairway, fringe = self.by_surface(cleaned)["fairway"], self.by_surface(cleaned)["fringe"]
        self.assertFalse(polygon(fairway["outline_m"]).Intersects(polygon(fringe["outline_m"])))
        self.assertAlmostEqual(polygon(fairway["outline_m"]).Distance(polygon(fringe["outline_m"])), FAIRWAY_FRINGE_GAP_M, delta=.02)
        # The approach keeps its length; nothing of the fairway is left behind the green.
        self.assertTrue(polygon(fairway["outline_m"]).Contains(polygon(box(0, -14, 86, 14))))
        self.assertLess(max(x for x, _ in fairway["outline_m"]), 100.01)
        self.assert_separate(cleaned)

    def test_a_green_inside_a_wider_fairway_keeps_its_ring_nested(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, -40, 200, 40)), ("green", box(90, -10, 115, 10))), smooth_m=None)
        fairway, fringe = self.by_surface(cleaned)["fairway"], self.by_surface(cleaned)["fringe"]
        # The terrain fills a hole with what nests inside it, so this fairway meets the fringe directly.
        self.assertTrue(polygon(fairway["outline_m"]).Contains(polygon(fringe["outline_m"])))
        self.assert_separate(cleaned)

    def test_the_ring_narrows_beside_a_mapped_bunker_instead_of_moving_it(self):
        cleaned = clean_regions(self.regions(("green", box(0, 0, 30, 30)), ("bunker", box(31.5, 10, 40, 20)),
                                             ("bunker", box(-6, 10, -3, 20))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fringe", "green", "bunker", "bunker"])
        fringe, green = cleaned[0], cleaned[1]
        bunkers = [polygon(r["outline_m"]) for r in cleaned[2:]]
        self.assertEqual(sorted(round(b.GetArea()) for b in bunkers), [30, 85])
        ring = polygon(fringe["outline_m"])
        self.assertGreaterEqual(boundary_gap(fringe, green), FRINGE_MIN_WIDTH_M - .02)
        # 1.5 m from the green there is room only for the narrowest ring; 3 m away the bunker keeps its full clearance.
        self.assertAlmostEqual(ring.Distance(bunkers[0]) if bunkers[0].GetArea() > 50 else ring.Distance(bunkers[1]),
                               1.5 - FRINGE_MIN_WIDTH_M, delta=.05)
        self.assertGreaterEqual(min(ring.Distance(b) for b in bunkers), 1.5 - FRINGE_MIN_WIDTH_M - .05)
        far = bunkers[1] if bunkers[1].GetArea() < 50 else bunkers[0]
        self.assertGreaterEqual(ring.Distance(far), FRINGE_CLEARANCE_M - .05)
        # Away from the bunkers the ring keeps its full width.
        self.assertTrue(ring.Contains(polygon([[15, -1.9], [15.1, -1.9], [15.1, -1.8]])))
        self.assert_separate(cleaned)

    def test_greens_close_together_share_one_fringe(self):
        cleaned = clean_regions(self.regions(("green", box(0, 0, 20, 20)), ("green", box(23, 0, 43, 20))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fringe", "green", "green"])
        self.assert_separate(cleaned)

    def test_a_bunker_on_the_fairway_edge_cuts_the_fairway(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, -15, 100, 15)), ("bunker", box(40, 10, 50, 20))), smooth_m=None)
        fairway, bunker = cleaned
        self.assertAlmostEqual(polygon(bunker["outline_m"]).GetArea(), 100, delta=0.5)
        self.assertFalse(polygon(fairway["outline_m"]).Intersects(polygon(bunker["outline_m"])))
        self.assert_separate(cleaned)

    def test_a_bunker_that_overlaps_a_green_gives_way(self):
        cleaned = clean_regions(self.regions(("green", box(0, 0, 30, 30)), ("bunker", box(25, 10, 40, 20))), smooth_m=None)
        _, green, bunker = cleaned
        self.assertEqual(green["outline_m"], box(0, 0, 30, 30))
        self.assertGreater(boundary_gap(green, bunker), 1.0)

    def test_a_bunker_or_tee_closer_to_a_green_than_its_narrowest_fringe_gives_way(self):
        # As hole 3's greenside bunker at Campestre, 0.34 m from the green: the narrowest ring would reach it.
        for surface in ("bunker", "tee"):
            with self.subTest(surface=surface):
                cleaned = clean_regions(self.regions(("green", box(0, 0, 30, 30)), (surface, box(30.3, 10, 40, 20))),
                                        smooth_m=None)
                found = self.by_surface(cleaned)
                fringe, green, other = found["fringe"], found["green"], found[surface]
                self.assertEqual(green["outline_m"], box(0, 0, 30, 30))
                self.assertGreater(boundary_gap(green, other), 1.0)
                self.assertGreaterEqual(boundary_gap(fringe, green), FRINGE_MIN_WIDTH_M - .02)
                self.assert_separate(cleaned)

    def test_overlapping_outlines_of_one_surface_merge(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, 0, 50, 20)), ("fairway", box(40, 0, 90, 20))), smooth_m=None)
        self.assertEqual(len(cleaned), 1)
        self.assertAlmostEqual(polygon(cleaned[0]["outline_m"]).GetArea(), 1800, delta=1)

    def test_growing_around_one_tee_that_reaches_the_next_is_settled(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, -10, 100, 10)), ("tee", box(-3, -3, 1, 3)),
                                             ("tee", box(-7.4, -3, -3.6, 3))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fairway", "tee", "tee"])
        self.assert_separate(cleaned)

    def test_slivers_are_dropped(self):
        cleaned = clean_regions(self.regions(("green", box(0, 0, 30, 30)), ("bunker", box(29, 0, 31.2, 1))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fringe", "green"])

    def test_regions_come_out_in_drawing_order_with_stable_ids(self):
        cleaned = clean_regions(self.regions(("bunker", box(200, 0, 210, 10)), ("green", box(100, 0, 130, 30)),
                                             ("tee", box(0, 0, 5, 10)), ("fairway", box(20, 0, 80, 30))), smooth_m=None)
        self.assertEqual([r["surface"] for r in cleaned], ["fairway", "tee", "fringe", "green", "bunker"])
        self.assertEqual([r["id"] for r in cleaned], ["way/3", "way/2", "fringe/way/1", "way/1", "way/0"])

    def test_smoothing_keeps_every_outline_separate(self):
        cleaned = clean_regions(self.regions(("fairway", box(0, -15, 100, 15)), ("green", box(90, -10, 115, 10)),
                                             ("bunker", box(60, 12, 70, 22))), smooth_m=1.0)
        self.assertEqual(len(cleaned), 4)
        self.assert_separate(cleaned)


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class CupTests(unittest.TestCase):
    GREEN = box(0, 0, 30, 30)

    def test_the_cup_stays_clear_of_the_edge_and_slopes(self):
        def slope(x, _y):
            return 0.08 if x < 15 else 0.01
        cup, note = choose_cup(self.GREEN, [10, 15], slope)
        self.assertIsNone(note)
        self.assertGreaterEqual(cup[0], 15)
        self.assertGreaterEqual(polygon(self.GREEN).Boundary().Distance(ogr.CreateGeometryFromWkt(f"POINT ({cup[0]} {cup[1]})")), 4)

    def test_a_steep_green_falls_back_and_asks_for_review(self):
        cup, note = choose_cup(self.GREEN, [15, 15], lambda _x, _y: 0.06)
        self.assertEqual(cup, [15.0, 15.0])
        self.assertIn("slope", note)

    def test_without_a_green_the_route_end_is_used(self):
        cup, note = choose_cup(None, [5, 5], flat)
        self.assertEqual(cup, [5, 5])
        self.assertIn("green", note)


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class TeeTests(unittest.TestCase):
    ROUTE = [[0, 0], [0, 200], [100, 200]]

    def test_forward_tees_move_along_the_route_by_their_yardage(self):
        tees = place_tees(self.ROUTE, {"Blue": 300, "Red": 250})
        self.assertEqual(tees["Blue"], [0, 0])
        self.assertAlmostEqual(tees["Red"][1], 50 * 0.9144, places=3)

    def test_a_tee_on_a_bank_moves_to_the_nearest_level_ground(self):
        def slope(x, y):  # Level terraces at y 0-12 and y 40-55 beside the route; banks elsewhere.
            return 0.01 if (-4 <= x <= 4 and (0 <= y <= 12 or 40 <= y <= 55)) else 0.2
        tees, notes = level_tees(self.ROUTE, {"Blue": 300, "Red": 270}, {"Blue": [0, 2], "Red": [0, 27.4]}, slope)
        self.assertEqual(tees["Blue"], [0, 2])
        self.assertEqual(notes, [])
        self.assertTrue(40 <= tees["Red"][1] <= 43 or 9 <= tees["Red"][1] <= 12, tees["Red"])

    def test_a_tee_in_a_lake_moves_to_dry_level_ground(self):
        def wet(x, y):  # A lake 50 m across the route, from y 20 to 70.
            return -25 <= x <= 25 and 20 <= y <= 70
        tees, notes = level_tees(self.ROUTE, {"Blue": 300, "Red": 260}, {"Blue": [0, 0], "Red": [0, 36.6]}, flat, wet)
        self.assertEqual(tees["Blue"], [0, 0])
        self.assertEqual(notes, [])
        self.assertFalse(wet(*tees["Red"]), tees["Red"])
        self.assertLess(math.dist(tees["Red"], [0, 36.6]), 40)

    def test_without_dry_ground_nearby_the_tee_stays_and_is_noted(self):
        tees, notes = level_tees(self.ROUTE, {"Blue": 300}, {"Blue": [0, 0]}, flat, lambda _x, _y: True)
        self.assertEqual(tees["Blue"], [0, 0])
        self.assertIn("Blue tee", notes[0])
        self.assertIn("dry", notes[0])

    def test_without_level_ground_nearby_the_tee_stays_and_is_noted(self):
        tees, notes = level_tees(self.ROUTE, {"Blue": 300}, {"Blue": [0, 0]}, lambda _x, _y: 0.3)
        self.assertEqual(tees["Blue"], [0, 0])
        self.assertIn("Blue tee", notes[0])

    def boxes(self, *outlines, sets=()):
        return [{"outline_m": outline, "sets": list(sets[i]) if i < len(sets) else []} for i, outline in enumerate(outlines)]

    def test_each_set_stands_in_the_mapped_box_that_keeps_its_yardage(self):
        yards = {"Blue": 300, "Red": 250}  # Red stands 45.7 m ahead of the back tee.
        tees, notes = box_tees(self.ROUTE, yards, place_tees(self.ROUTE, yards),
                               self.boxes(box(-5, -5, 5, 5), box(10, 40, 20, 52)))
        self.assertEqual(tees["Blue"], [0, 0], "a set already standing in a box keeps its place")
        self.assertTrue(polygon(box(11, 41, 19, 51)).Contains(point_at(tees["Red"])), tees["Red"])
        self.assertAlmostEqual(tees["Red"][1], 50 * 0.9144, delta=1.0)
        self.assertEqual(notes, [])

    def test_a_set_no_mapped_box_fits_is_left_out(self):
        yards = {"Blue": 300, "Red": 250}
        tees, _ = box_tees(self.ROUTE, yards, place_tees(self.ROUTE, yards),
                           self.boxes(box(-5, -5, 5, 5), box(10, 120, 20, 130)))
        self.assertEqual(list(tees), ["Blue"])

    def test_a_box_tagged_with_a_set_holds_that_set_whatever_its_yardage(self):
        yards = {"Blue": 300, "White": 280, "Red": 250}
        # The Red box stands 85 m ahead of the back tee, 39 m past Red's yardage; White fits the untagged box.
        boxes = self.boxes(box(-5, -5, 5, 5), box(-4, 14, 4, 22), box(10, 80, 20, 90), sets=[["blue"], [], ["red"]])
        tees, notes = box_tees(self.ROUTE, yards, place_tees(self.ROUTE, yards), boxes)
        self.assertTrue(polygon(box(10, 80, 20, 90)).Contains(point_at(tees["Red"])), tees["Red"])
        self.assertTrue(polygon(box(-4, 14, 4, 22)).Contains(point_at(tees["White"])), tees["White"])
        self.assertEqual(len(notes), 1)
        self.assertIn("Red tee box stands", notes[0])

    def test_tee_tags_name_sets_whatever_their_case(self):
        self.assertEqual(tee_colours("Red; white"), ["red", "white"])
        self.assertEqual(tee_colours(None), [])

    def test_a_tee_box_beside_a_green_belongs_to_the_next_hole(self):
        first = ([[0, 0], [0, 300]], {"Blue": 330, "Red": 300})
        second = ([[20, 320], [200, 320]], {"Blue": 200, "Red": 170})
        beside, back = self.boxes(box(14, 312, 26, 328), box(-4, -4, 4, 4))
        self.assertEqual(boxes_by_hole([beside, back], {1: first, 2: second}), {2: [beside], 1: [back]})

    def test_tee_pads_line_up_with_the_route_and_merge_when_they_overlap(self):
        pads = tee_pads(7, self.ROUTE, {"Blue": [0, 0], "White": [0, 4], "Red": [0, 60]})
        self.assertEqual(len(pads), 2)
        self.assertTrue(all(p["surface"] == "tee" and p["id"].startswith("tee/7/") for p in pads))
        long_pad = polygon(pads[0]["outline_m"]).GetEnvelope()
        self.assertGreater(long_pad[3] - long_pad[2], long_pad[1] - long_pad[0])


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class MakeLayoutTests(unittest.TestCase):
    """One mapped hole, 290 m from the back tee to the green, with a course boundary around it."""
    YARDS = {"Blue": [300], "Red": [270]}

    def setUp(self):
        wgs, utm = osr.SpatialReference(), osr.SpatialReference()
        wgs.ImportFromEPSG(4326)
        utm.ImportFromEPSG(32610)
        for reference in (wgs, utm):
            reference.SetAxisMappingStrategy(osr.OAMS_TRADITIONAL_GIS_ORDER)
        east, north, _ = osr.CoordinateTransformation(wgs, utm).TransformPoint(-120.7, 35.6)
        back = osr.CoordinateTransformation(utm, wgs)

        def lonlat(points):
            return [list(back.TransformPoint(east + x, north + y)[:2]) for x, y in points]

        def area(fid, kind, points):
            return {"id": fid, "properties": {"kind": kind}, "geometry": {"type": "Polygon", "coordinates": [lonlat([*points, points[0]])]}}
        self.area = area
        self.config = {"name": "Test", "crs": "EPSG:32610", "origin_m": [east, north, 0], "hole_count": 1, "par": [4],
                       "tee_yards": self.YARDS}
        self.collection = {"attribution": "test", "license": "test", "features": [
            area("way/1", "course_boundary", box(-100, -50, 100, 400)),
            area("way/2", "green", box(-15, 270, 15, 300)),
            {"id": "way/3", "properties": {"kind": "hole", "ref": "1"},
             "geometry": {"type": "LineString", "coordinates": lonlat([[0, 0], [0, 290]])}}]}

    def tee_regions(self, layout, point):
        return [r for r in layout["regions"] if r["surface"] == "tee" and polygon(r["outline_m"]).Contains(point_at(point))]

    def test_every_tee_set_gets_a_pad(self):
        layout = make_layout(self.config, self.collection)
        for name, tee in layout["holes"][0]["tees_m"].items():
            self.assertTrue(self.tee_regions(layout, tee), name)

    def test_a_corrected_tee_gets_its_pad_where_the_author_placed_it(self):
        mapped = make_layout(self.config, self.collection)["holes"][0]["tees_m"]["Red"]
        layout = make_layout(self.config, self.collection, corrections={"holes": {"1": {"tees_m": {"Red": [20, 60]}}}})
        self.assertEqual(layout["holes"][0]["tees_m"]["Red"], mapped, "the layout keeps the map estimate for Save corrections")
        self.assertTrue(self.tee_regions(layout, [20, 60]))
        self.assertFalse(self.tee_regions(layout, mapped))

    def test_the_play_area_holds_the_boundary_with_a_margin_and_no_surface_edge_crosses_it(self):
        self.collection["features"] += [self.area("way/4", "fairway", box(-20, 380, 20, 450)),  # Reaches past the boundary.
                                        self.area("way/5", "fairway", box(600, 0, 640, 40))]    # Far outside it.
        layout = make_layout(self.config, self.collection)
        play = polygon(layout["play_area_m"])
        self.assertTrue(play.Contains(polygon(box(-100, -50, 100, 400)).Buffer(PLAY_AREA_MARGIN_M - 1)))
        for region in layout["regions"]:
            gap = play.Boundary().Distance(polygon(region["outline_m"]))
            self.assertGreater(gap, PLAY_AREA_CLEARANCE_M - 1, region["id"])
        self.assertTrue(play.Contains(polygon(box(-20, 380, 20, 450))))
        self.assertFalse(play.Intersects(polygon(box(600, 0, 640, 40))))

    def test_an_author_green_is_cleaned_like_a_mapped_one_and_takes_the_cup(self):
        self.collection["features"] = [f for f in self.collection["features"] if f["id"] != "way/2"]
        unmapped = make_layout(self.config, self.collection)
        self.assertIn("no mapped green at the end of the route", unmapped["holes"][0]["review"])
        corrections = {"features": {"author/green/1": {"surface": "green", "outline_m": box(-15, 270, 15, 300)}}}
        layout = make_layout(self.config, self.collection, corrections=corrections)
        self.assertNotIn("no mapped green at the end of the route", layout["holes"][0]["review"])
        ids = {r["id"]: r["surface"] for r in layout["regions"]}
        self.assertEqual(ids["author/green/1"], "green")
        self.assertEqual(ids["fringe/author/green/1"], "fringe")
        self.assertTrue(polygon(box(-15, 270, 15, 300)).Contains(point_at(layout["holes"][0]["cup_m"])))

    def test_tees_are_kept_out_of_mapped_water(self):
        self.collection["features"].append(self.area("way/6", "water", box(-30, 20, 30, 80)))
        layout = make_layout(self.config, self.collection)
        red = layout["holes"][0]["tees_m"]["Red"]  # 30 yd ahead of the back tee: 27.4 m, inside the lake.
        lake = polygon(box(-30, 20, 30, 80))
        self.assertGreaterEqual(lake.Distance(point_at(red)), TEE_WATER_CLEARANCE_M - 0.1, red)
        for pad in self.tee_regions(layout, red):
            self.assertGreater(lake.Distance(polygon(pad["outline_m"])), 1.0, "the whole pad is dry")
        self.assertEqual(layout["holes"][0]["review"], [])

    def test_tee_sets_stand_in_mapped_tee_boxes_which_are_their_pads(self):
        self.collection["features"] += [self.area("way/7", "tee", box(-4, -6, 4, 6)),
                                        self.area("way/8", "tee", box(6, 21, 14, 34))]
        layout = make_layout(self.config, self.collection, slope_at=lambda _x, y: 0.3 if y < 100 else 0.0)  # Steep tees.
        tees, hole = layout["holes"][0]["tees_m"], layout["holes"][0]
        self.assertLess(math.dist(tees["Blue"], [0, 0]), 0.05)
        self.assertAlmostEqual(tees["Red"][1], 30 * 0.9144, delta=1.0)
        self.assertEqual(sorted(r["id"] for r in layout["regions"] if r["surface"] == "tee"), ["way/7", "way/8"])
        self.assertEqual(hole["review"], [], "a mapped box is level ground whatever the survey says")

    def test_a_set_no_mapped_box_fits_gets_a_pad_along_the_route_and_a_note(self):
        self.collection["features"].append(self.area("way/7", "tee", box(-4, -6, 4, 6)))
        layout = make_layout(self.config, self.collection)
        hole = layout["holes"][0]
        self.assertEqual(hole["review"], ["no mapped tee box fits Red (270 yd)"])
        self.assertEqual([r["id"] for r in self.tee_regions(layout, hole["tees_m"]["Red"])], ["tee/1/Red"])

    def test_a_tee_tag_from_the_map_names_the_set_its_box_holds_even_well_off_the_line(self):
        tagged = self.area("way/8", "tee", box(-49, 21, -41, 34))  # 45 m left of the line, 27 m ahead.
        tagged["properties"]["tee"] = "red"
        self.collection["features"] += [self.area("way/7", "tee", box(-4, -6, 4, 6)), tagged]
        layout = make_layout(self.config, self.collection)
        self.assertTrue(polygon(box(-49, 21, -41, 34)).Contains(point_at(layout["holes"][0]["tees_m"]["Red"])))
        self.assertEqual(layout["holes"][0]["review"], [])
        del tagged["properties"]["tee"]  # Untagged, it is too far off the line to be this hole's.
        layout = make_layout(self.config, self.collection)
        self.assertFalse(polygon(box(-49, 21, -41, 34)).Contains(point_at(layout["holes"][0]["tees_m"]["Red"])))

    def test_a_mapped_tee_area_too_large_for_a_tee_box_holds_no_tee_set(self):
        self.collection["features"].append(self.area("way/9", "tee", box(-40, -20, 40, 60)))  # 6,400 m2, a fairway.
        layout = make_layout(self.config, self.collection)
        self.assertEqual(layout["holes"][0]["review"], [])
        self.assertAlmostEqual(layout["holes"][0]["tees_m"]["Red"][1], 30 * 0.9144, delta=0.05)

    def test_an_estimate_the_map_now_holds_is_left_out_and_listed(self):
        corrections = {"features": {"author/green/1": {"surface": "green", "outline_m": box(-12, 268, 12, 298)},
                                    "author/fairway/1": {"surface": "fairway", "outline_m": box(-10, 100, 10, 200)}}}
        layout = make_layout(self.config, self.collection, corrections=corrections)
        self.assertEqual(layout["mapped_estimates"], {"author/green/1": "way/2"})
        ids = {r["id"] for r in layout["regions"]}
        self.assertNotIn("author/green/1", ids)
        self.assertIn("author/fairway/1", ids)
        self.assertNotIn("mapped_estimates", make_layout(self.config, self.collection))

    def test_corrections_for_a_hole_the_course_lacks_fail(self):
        with self.assertRaises(ValueError):
            make_layout(self.config, self.collection, corrections={"holes": {"7": {"tees_m": {"Red": [20, 60]}}}})

    def test_a_mapped_rough_is_its_holes_grass_with_bare_desert_right_outside_it(self):
        self.collection["features"] += [self.area("way/4", "fairway", dense_box(-15, 100, 15, 250)),
                                        self.area("way/5", "rough", dense_box(-25, 20, 25, 310)),
                                        self.area("way/7", "tee", dense_box(-4, -6, 4, 6))]  # 14 m short of the rough.
        layout = make_layout(self.config, self.collection)
        self.assertEqual([r["id"] for r in layout["regions"] if r["surface"] == "rough"], ["way/5"])
        self.assertEqual(drawn_at(layout, [0, 150]), "fairway")
        self.assertEqual(drawn_at(layout, [-20, 150]), "rough")
        self.assertEqual(drawn_at(layout, [-27, 150]), "bare", "the desert starts at the rough's edge")
        self.assertEqual(drawn_at(layout, [-40, 150]), "bare", "and covers the rough band the ground would draw")
        self.assertEqual(drawn_at(layout, [0, 0]), "tee")
        self.assertEqual(drawn_at(layout, [-9, 0]), "bare", "a tee outside the rough stands in the desert")
        self.assertEqual(drawn_at(layout, [-4.1, 0]), "bare", "right up to its edge")
        self.assertIn("outside the mapped rough, in bare desert: way/7", layout["holes"][0]["review"])
        self.assertNotIn(NO_ROUGH_NOTE, layout["holes"][0]["review"])
        self.assertTrue(polygon(layout["play_area_m"]).Contains(polygon(box(-45, 0, 45, 300))))

    def test_without_a_mapped_rough_there_is_no_bare_ground(self):
        self.collection["features"].append(self.area("way/4", "fairway", dense_box(-15, 100, 15, 250)))
        layout = make_layout(self.config, self.collection)
        surfaces = {r["surface"] for r in layout["regions"]}
        self.assertFalse(surfaces & {"rough", "bare", "native"}, surfaces)
        self.assertNotIn(NO_ROUGH_NOTE, layout["holes"][0]["review"], "a course that maps no rough is not asked for it")


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class MappedRoughTests(unittest.TestCase):
    HOLES = [{"number": 1, "routing_m": [[0, 0], [0, 250]]}, {"number": 2, "routing_m": [[27.5, 170.5], [200, 170.5]]}]
    FAIRWAY = {"id": "way/1", "surface": "fairway", "outline_m": dense_box(-15, 100, 15, 250)}
    ROUGH = {"id": "way/2", "surface": "rough", "outline_m": dense_box(-25, 90, 25, 260)}

    def test_play_of_a_hole_without_mapped_rough_keeps_its_band(self):
        bunker = {"id": "way/3", "surface": "bunker", "outline_m": dense_box(27, 170, 28, 171)}  # Hole 2's, 2 m off.
        regions, outside = shape_with_rough([self.FAIRWAY, bunker], [self.ROUGH], self.HOLES)
        layout = {"regions": regions + [self.FAIRWAY, bunker]}
        self.assertEqual(outside, {})
        self.assertEqual(drawn_at(layout, [-35, 150]), "bare")
        self.assertEqual(drawn_at(layout, [36, 170]), "native", "the ground keeps hole 2's band round its bunker")
        for region in regions:
            if region["surface"] == "bare":
                gap = polygon(region["outline_m"]).Boundary().Distance(polygon(bunker["outline_m"]))
                self.assertGreater(gap, BAND_REACH_M - 0.1, region["id"])

    def test_roughs_settled_round_one_surface_never_cross(self):
        # The tee is 60 % in the first rough, which grows round it, and 37 % in the second, which gives way to it: two
        # of Campestre's mapped roughs met round hole 11's tees so.
        tee = {"id": "tee/1/Blue", "surface": "tee", "outline_m": box(-6, -2, 4, 2)}
        roughs = [{"id": "way/5", "surface": "rough", "outline_m": dense_box(-20, -20, 0, 20)},
                  {"id": "way/6", "surface": "rough", "outline_m": dense_box(1, -20, 20, 20)}]
        regions, _ = shape_with_rough([tee], roughs, self.HOLES)
        shapes = {r["id"]: polygon(r["outline_m"]) for r in regions}
        outlines = list(shapes.values())
        for i, a in enumerate(outlines):
            for b in outlines[i + 1:]:
                self.assertFalse(a.Boundary().Intersects(b.Boundary()), list(shapes))
        self.assertTrue(shapes["way/5"].Contains(polygon(tee["outline_m"])))

    def test_roughs_that_share_an_edge_are_caught_and_roughs_that_touch_at_a_corner_are_not(self):
        def rough(rid, outline):
            return {"id": rid, "surface": "rough", "outline_m": outline}
        with self.assertRaisesRegex(ValueError, "way/5"):
            _check_separate([rough("way/5", box(0, 0, 10, 10)), rough("way/6", box(10, 2, 20, 8))])
        _check_separate([rough("way/5", box(0, 0, 10, 10)), rough("way/6", box(10, 10, 20, 20))])

    def test_a_rough_under_another_surface_is_left_out(self):
        bunker = {"id": "way/3", "surface": "bunker", "outline_m": box(0, 0, 20, 20)}
        island = {"id": "way/4", "surface": "rough", "outline_m": dense_box(5, 5, 10, 10)}  # Grass in the bunker.
        self.assertEqual(shape_with_rough([bunker], [island], self.HOLES), ([], {}))

    def test_a_rough_grows_round_a_surface_it_mostly_holds_and_gives_way_to_one_it_barely_reaches(self):
        for outline, held in ((dense_box(18, 150, 28, 160), True), (dense_box(22, 150, 32, 160), False)):  # 70 % and 30 % inside.
            with self.subTest(held=held):
                tee = {"id": "way/3", "surface": "tee", "outline_m": outline}
                regions, _ = shape_with_rough([self.FAIRWAY, tee], [self.ROUGH], self.HOLES)
                rough = polygon(next(r["outline_m"] for r in regions if r["surface"] == "rough"))
                inside = polygon(outline).Intersection(rough).GetArea()
                self.assertAlmostEqual(inside, 100.0 if held else 0.0, delta=1.0)
                self.assertFalse(rough.Boundary().Intersects(polygon(outline).Boundary()))

    def test_the_holes_a_mapped_rough_shapes_are_known_so_the_others_are_flagged(self):
        # The course maps its rough, so a hole without one is flagged for review: its rough is the blended band.
        ground, _ = shape_with_rough([self.FAIRWAY], [self.ROUGH], self.HOLES)
        self.assertEqual(_rough_shaped_holes(ground, [self.FAIRWAY], self.HOLES), {1})
        self.assertEqual(_rough_shaped_holes([], [self.FAIRWAY], self.HOLES), set())

    def test_a_bunker_at_the_roughs_edge_has_grass_on_the_holes_side_and_desert_behind(self):
        # Hole 1's bunkers by the edge at x = 25: 70 % inside, 30 % inside, inside 0.1 m from the edge, 2 m outside and
        # 2.9 m outside. The grass meets the sand on the hole's side, BUNKER_SEAM_M off, and the desert meets it behind:
        # a rough holding the sand kept a rim of grass behind it, as Campestre's hole 2 green bunker showed. With the
        # lake south of the rough, the desert's outer edge runs along the rough, as there beside hole 1's band: it
        # kept 0.5 m off the sand, and the native ground between grew rough.
        lake = dense_box(-5, 60, 5, 75)
        for outline, water in itertools.product(
                (dense_box(18, 110, 28, 120), dense_box(22, 110, 32, 120), dense_box(16.5, 110, 24.9, 120),
                 dense_box(27, 110, 35, 120), dense_box(27.9, 110, 35, 120)), ((), (lake,))):
            with self.subTest(outline=outline[0], lake=bool(water)):
                bunker = {"id": "way/3", "surface": "bunker", "outline_m": outline}
                regions, _ = shape_with_rough([self.FAIRWAY, bunker], [self.ROUGH], self.HOLES, water)
                layout = {"regions": regions + [self.FAIRWAY, bunker]}
                left, right = min(x for x, _ in outline), max(x for x, _ in outline)
                self.assertEqual(drawn_at(layout, [left - 0.1, 115]), "rough", "the grass meets the sand")
                self.assertNotEqual(drawn_at(layout, [left - 0.025, 115]), "bare", "the seam reads as grass")
                if left > 25:
                    self.assertEqual(drawn_at(layout, [(25 + left) / 2, 115]), "rough", "with no desert between")
                # Near the sand, the strip of native ground between the rough and the desert narrows evenly, from
                # ROUGH_GAP_M at GAP_M from the sand to the seam: no step where the desert comes in to the sand.
                rough = polygon(next(r["outline_m"] for r in regions if r["surface"] == "rough"))
                for bare in (polygon(r["outline_m"]) for r in regions if r["surface"] == "bare"):
                    edge = bare.Boundary().Clone()
                    edge.Segmentize(0.02)
                    for i in range(edge.GetPointCount()):
                        at = point_at(edge.GetPoint_2D(i))
                        sand = at.Distance(polygon(outline))
                        if BUNKER_SEAM_M < sand < GAP_M:
                            taper = ROUGH_GAP_M * sand / GAP_M
                            self.assertLess(abs(at.Distance(rough) - taper), 0.05, edge.GetPoint_2D(i))
                self.assertEqual(drawn_at(layout, [right - 0.1, 115]), "bunker")
                for y in (110.5, 115, 119.5):
                    self.assertEqual(drawn_at(layout, [right + 0.08, y]), "bare", "the desert right behind, no grass")
                self.assertEqual(drawn_at(layout, [25.5, 140]), "bare", "the edge away from the bunker stays put")
                rough = polygon(next(r["outline_m"] for r in regions if r["surface"] == "rough"))
                seam = rough.Distance(polygon(outline))
                self.assertTrue(0.02 < seam <= BUNKER_SEAM_M + 1e-6, f"the sand is drawn in the desert, {seam} m off")
                shapes = [polygon(r["outline_m"]) for r in layout["regions"]]
                for i, a in enumerate(shapes):
                    for b in shapes[i + 1:]:
                        self.assertFalse(a.Boundary().Intersects(b.Boundary()))

    def test_a_traced_hook_or_notch_in_the_rough_is_rounded_off(self):
        # Hole 3's mapped rough had two hooks 1 m wide; each read as a ragged tooth on the edge.
        outline = dense([[-25, 90], [25, 90], [25, 200], [29, 200], [29, 201], [25, 201], [25, 260], [-25, 260],
                         [-25, 151], [-21, 151], [-21, 150], [-25, 150]])
        regions, _ = shape_with_rough([self.FAIRWAY], [{"id": "way/2", "surface": "rough", "outline_m": outline}],
                                      self.HOLES)
        layout = {"regions": regions + [self.FAIRWAY]}
        self.assertEqual(drawn_at(layout, [27, 200.5]), "bare", "the hook is gone")
        self.assertEqual(drawn_at(layout, [-23, 150.5]), "rough", "the notch is filled")
        self.assertEqual(drawn_at(layout, [24.5, 120]), "rough", "and the edge elsewhere stays put")
        self.assertEqual(drawn_at(layout, [-24.5, 120]), "rough")

    def test_a_rough_narrower_than_the_rounding_is_kept_as_mapped(self):
        # A second rough of the hole, a strip 2 m wide beside the first: rounding it off would erase it.
        strip = {"id": "way/4", "surface": "rough", "outline_m": dense_box(-40, 120, -38, 200)}
        regions, _ = shape_with_rough([self.FAIRWAY], [self.ROUGH, strip], self.HOLES)
        self.assertEqual(drawn_at({"regions": regions + [self.FAIRWAY]}, [-39, 160]), "rough")

    def test_a_bay_in_the_sand_is_grass_on_the_holes_side_and_desert_behind(self):
        # As Campestre's hole 2 green bunker: 0.25 m out, a bay 2 m wide opening onto the grass and one onto the desert.
        outline = dense([[25.25, 110], [35, 110], [35, 114], [32, 114], [32, 116], [35, 116], [35, 120], [25.25, 120],
                         [25.25, 116], [28, 116], [28, 114], [25.25, 114]])
        bunker = {"id": "way/3", "surface": "bunker", "outline_m": outline}
        regions, _ = shape_with_rough([self.FAIRWAY, bunker], [self.ROUGH], self.HOLES)
        layout = {"regions": regions + [self.FAIRWAY, bunker]}
        self.assertEqual(drawn_at(layout, [27, 115]), "rough")
        self.assertEqual(drawn_at(layout, [33, 115]), "bare")

    def test_the_grass_meets_the_sand_round_the_end_of_a_bunker_along_the_edge(self):
        # As Campestre's way/-100009: 0.2 m out along the rough's edge, its end leaving the edge at an angle. Desert
        # showed there in a narrow wedge between the rough's edge and the sand.
        outline = [[25.2, 110], [33, 110], [33, 126], [29.8, 124], [25.2, 120]]
        bunker = {"id": "way/3", "surface": "bunker", "outline_m": outline}
        regions, _ = shape_with_rough([self.FAIRWAY, bunker], [self.ROUGH], self.HOLES)
        rough, sand = polygon(next(r["outline_m"] for r in regions if r["surface"] == "rough")), polygon(outline)
        between = polygon(self.ROUGH["outline_m"]).Buffer(0.3, 16).Intersection(sand.Buffer(0.3, 16))
        desert = between.Difference(rough).Difference(sand.Buffer(BUNKER_SEAM_M + 0.03, 16))
        self.assertLess(desert.GetArea(), 0.02)

    def test_a_bunker_beyond_reach_or_deep_inside_leaves_the_rough_as_mapped(self):
        alone, _ = shape_with_rough([self.FAIRWAY], [self.ROUGH], self.HOLES)
        mapped = polygon(next(r["outline_m"] for r in alone if r["surface"] == "rough")).GetArea()
        # 3.5 m out; 4 m in; 0.7 m in, as the author traced hole 3's edge behind two bunkers.
        for outline, surface in ((dense_box(28.5, 110, 35, 120), "bare"), (dense_box(17, 110, 21, 120), "rough"),
                                 (dense_box(17, 110, 24.3, 120), "rough")):
            with self.subTest(outline=outline[0]):
                bunker = {"id": "way/3", "surface": "bunker", "outline_m": outline}
                regions, _ = shape_with_rough([self.FAIRWAY, bunker], [self.ROUGH], self.HOLES)
                layout = {"regions": regions + [self.FAIRWAY, bunker]}
                self.assertEqual(drawn_at(layout, [min(x for x, _ in outline) - 0.5, 115]), surface)
                if surface == "rough":
                    self.assertEqual(drawn_at(layout, [max(x for x, _ in outline) + 0.35, 115]), "rough", "as mapped")
                rough = polygon(next(r["outline_m"] for r in regions if r["surface"] == "rough"))
                self.assertAlmostEqual(rough.GetArea(), mapped, delta=0.1)

    def test_a_back_tee_far_out_on_the_line_of_play_is_an_island_too(self):
        back = {"id": "way/4", "surface": "tee", "outline_m": box(-4, 20, 4, 30)}  # 60 m short of the rough, on the line.
        aside = {"id": "way/5", "surface": "tee", "outline_m": box(-64, 20, -56, 30)}  # 60 m off the line.
        regions, outside = shape_with_rough([self.FAIRWAY, back, aside], [self.ROUGH], self.HOLES)
        layout = {"regions": regions + [self.FAIRWAY, back, aside]}
        self.assertEqual(outside, {1: ["way/4"]})
        self.assertEqual(drawn_at(layout, [4.1, 25]), "bare")
        self.assertEqual(drawn_at(layout, [-55.9, 25]), "native", "a tee off the line keeps its band")

    def test_the_desert_comes_up_to_a_tee_out_in_it(self):
        tee = {"id": "way/4", "surface": "tee", "outline_m": box(-4, 70, 4, 80)}  # 10 m short of the rough.
        regions, outside = shape_with_rough([self.FAIRWAY, tee], [self.ROUGH], self.HOLES)
        layout = {"regions": regions + [self.FAIRWAY, tee]}
        self.assertEqual(outside, {1: ["way/4"]})
        self.assertEqual(drawn_at(layout, [0, 75]), "tee")
        self.assertEqual(drawn_at(layout, [4.1, 75]), "bare", "no ring of other ground round the tee")


def drawn_at(layout, point):
    """The surface the terrain draws at point: a later region is drawn over an earlier one."""
    return next((r["surface"] for r in reversed(layout["regions"]) if polygon(r["outline_m"]).Contains(point_at(point))),
                "native")


def point_at(point):
    shape = ogr.Geometry(ogr.wkbPoint)
    shape.AddPoint_2D(*point)
    return shape


if __name__ == "__main__":
    unittest.main()
