# SPDX-License-Identifier: MIT
import math
import unittest

try:
    from osgeo import ogr, osr
except ImportError:  # The layout tools need GDAL's Python bindings; Unreal's Python does not have them.
    ogr = None

if ogr:
    from course_layout import (FAIRWAY_FRINGE_GAP_M, FRINGE_CLEARANCE_M, FRINGE_MIN_WIDTH_M, FRINGE_WIDTH_M,
                                     PLAY_AREA_CLEARANCE_M, PLAY_AREA_MARGIN_M, TEE_WATER_CLEARANCE_M, box_tees,
                                     boxes_by_hole, choose_cup, clean_regions, make_layout, join_route, level_tees,
                                     place_tees, rings_from_ways, route_length_m, tee_colours, tee_pads)


def box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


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


def point_at(point):
    shape = ogr.Geometry(ogr.wkbPoint)
    shape.AddPoint_2D(*point)
    return shape


if __name__ == "__main__":
    unittest.main()
