# SPDX-License-Identifier: MIT
import math
from pathlib import Path
import unittest

try:
    from osgeo import ogr, osr
except ImportError:
    ogr = None

if ogr:
    import practice_range
    from course_layout import _polygon, make_layout


def box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


def dense(x0, y0, x1, y1):
    """A box with a point every metre, as mapped ways have."""
    corners, points = box(x0, y0, x1, y1), []
    for (ax, ay), (bx, by) in zip(corners, corners[1:] + corners[:1]):
        steps = max(1, round(math.dist((ax, ay), (bx, by))))
        points += [[ax + (bx - ax) * i / steps, ay + (by - ay) * i / steps] for i in range(steps)]
    return points


def flat(_x, _y):
    return 0.0


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class PracticeRangeTests(unittest.TestCase):
    """A range 250 m long along +x, its practice green beside the tee, hole 1 above it and hole 2 off the edge."""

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

        def area(fid, kind, points, **tags):
            return {"type": "Feature", "id": fid, "properties": {"kind": kind, "golf": kind, **tags},
                    "geometry": {"type": "Polygon", "coordinates": [lonlat([*points, points[0]])]}}

        def route(number, points):
            return {"type": "Feature", "id": f"author/hole/{number}", "properties": {"kind": "hole", "ref": str(number)},
                    "geometry": {"type": "LineString", "coordinates": lonlat(points)}}
        self.area, self.route = area, route
        self.config = {"name": "Practice Range", "crs": "EPSG:32610", "origin_m": [east, north, 0], "hole_count": 2,
                       "par": [4, 3], "tee_yards": {"Blue": [300, 150]},
                       "practice_range": {"bounds_m": [-100, -120, 400, 200], "tee_m": [0, 0], "target_m": [240, 0],
                                          "cup_near_m": [-14, -60]},
                       "practice_ground": {"green_slope": 0.0175, "tee_slope": 0.01}}
        self.features = [
            area("way/1", "course_boundary", box(-900, -900, 900, 900)),
            area("way/-1", "tee", dense(-13, -35, 13, 35), tee="range_tee"),
            area("way/10", "fairway", dense(-23, -44, 243, 50), fairway="range"),
            area("way/-2", "bunker", dense(60, 10, 70, 20)),
            area("way/-9", "rough", dense(-19, -40, 20, 40)),
            area("way/-7", "green", dense(-20, -68, 11, -52), green="range_green"),
            area("way/-4", "rough", dense(-27, -75, 18, -46)),
            area("way/20", "green", dense(20, 130, 45, 155)),
            area("way/21", "fairway", dense(60, 125, 300, 160)),
            area("way/30", "fairway", dense(380, -50, 460, 50)),  # Reaches past the bounds.
            area("way/31", "water", dense(350, 150, 450, 190)),
            route(1, [[310, 142], [32, 142]]), route(2, [[380, 0], [520, 0]])]
        self.collection = {"attribution": "test", "license": "test", "features": self.features}

    def layout(self):
        return practice_range.make_layout(self.config, self.collection, flat)

    def region(self, layout, region_id):
        return next((r for r in layout["regions"] if r["id"] == region_id), None)

    def test_it_has_a_tee_a_target_line_and_a_cup_instead_of_holes(self):
        layout = self.layout()
        practice = layout["practice_range"]
        self.assertEqual(layout["holes"], [])
        self.assertEqual(practice["tee_m"], [0, 0])
        self.assertEqual(practice["target_m"], [240, 0])

    def test_the_cup_is_on_the_green_at_the_end_asked_for_clear_of_the_edge(self):
        layout = self.layout()
        cup = layout["practice_range"]["cup_m"]
        green = _polygon(self.region(layout, "way/-7")["outline_m"])
        point = ogr.CreateGeometryFromWkt(f"POINT ({cup[0]} {cup[1]})")
        self.assertTrue(green.Contains(point))
        self.assertGreaterEqual(green.Boundary().Distance(point), 4.0)
        self.assertLess(cup[0], -10)

    def test_the_rough_round_the_tee_is_drawn_over_the_range_and_under_the_tee(self):
        layout = self.layout()
        order = [r["id"] for r in layout["regions"]]
        self.assertIn("way/-9", order)
        self.assertLess(order.index("way/10"), order.index("way/-9"))
        self.assertLess(order.index("way/-9"), order.index("way/-1"))
        area = _polygon(self.region(layout, "way/-9")["outline_m"]).GetArea()
        self.assertAlmostEqual(area, 39 * 80, delta=60)

    def test_the_rough_round_the_green_stays(self):
        self.assertIsNotNone(self.region(self.layout(), "way/-4"))

    def test_only_surfaces_wholly_inside_the_bounds_are_drawn(self):
        layout = self.layout()
        self.assertIsNotNone(self.region(layout, "way/21"))
        self.assertIsNone(self.region(layout, "way/30"))
        self.assertEqual(layout["water"], [])

    def test_the_bounds_are_the_boundary_and_every_region_is_inside_the_play_area(self):
        layout = self.layout()
        self.assertEqual(layout["boundary_m"], [[-100, -120], [400, -120], [400, 200], [-100, 200]])
        play = _polygon(layout["play_area_m"])
        for region in layout["regions"]:
            self.assertTrue(play.Contains(_polygon(region["outline_m"])), region["id"])

    def test_the_ranges_own_surfaces_are_told_from_the_scenery(self):
        own = set(self.layout()["practice_range"]["own_regions"])
        self.assertTrue({"way/10", "way/-1", "way/-2", "way/-9", "way/-7", "way/-4", "fringe/way/-7"} <= own, own)
        self.assertFalse(own & {"way/20", "way/21", "fringe/way/20"}, own)

    def test_holes_inside_the_bounds_get_their_tee_pads_and_others_none(self):
        pads = [r["id"] for r in self.layout()["regions"] if r["id"].startswith("tee/")]
        self.assertEqual(pads, ["tee/1/Blue"])

    def test_the_practice_tee_is_no_tee_box_of_a_hole_that_starts_beside_it(self):
        self.features[-2] = self.route(1, [[-40, 0], [-40, 110], [32, 142]])  # 27 m from the practice tee.
        pads = {r["id"]: r for r in self.layout()["regions"] if r["id"].startswith("tee/")}
        self.assertEqual(list(pads), ["tee/1/Blue"])
        self.assertTrue(_polygon(pads["tee/1/Blue"]["outline_m"]).Contains(ogr.CreateGeometryFromWkt("POINT (-40 0)")))

    def test_bare_ground_squeezed_to_horns_between_two_grass_bands_is_left_to_them(self):
        horn = {"id": "bare/1", "surface": "bare", "outline_m": [[0, 0], [14, 3], [4, 8], [1, 30]]}
        ring = {"id": "bare/2", "surface": "bare", "outline_m": dense(100, 0, 180, 60)}
        rough = {"id": "way/5", "surface": "rough", "outline_m": [[200, 0], [204, 1], [201, 30]]}
        self.assertEqual(practice_range.without_horns([horn, ring, rough], _polygon(box(20, 0, 60, 40))), [ring, rough])

    def test_a_missing_part_is_named(self):
        self.collection["features"] = [f for f in self.features if f["id"] != "way/-7"]
        with self.assertRaisesRegex(ValueError, "green=range_green"):
            self.layout()

    def test_the_green_and_tee_are_the_ground_to_level(self):
        pads = {p["id"]: p for p in practice_range.levelled_ground(self.config, self.collection)}
        self.assertEqual(set(pads), {"way/-7", "way/-1"})
        self.assertEqual(pads["way/-7"]["slope"], 0.0175)
        self.assertEqual(pads["way/-1"]["slope"], 0.01)
        # The two blends must leave each other's surface alone: the green's fringe is levelled with it.
        gap = _polygon(pads["way/-7"]["outline_m"]).Distance(_polygon(pads["way/-1"]["outline_m"]))
        for own, other in (("way/-7", "way/-1"), ("way/-1", "way/-7")):
            self.assertLess(pads[own]["apron_m"] + pads[own]["blend_m"] + (pads[other]["apron_m"] if other == "way/-7" else 0), gap)

    def course(self, with_range=True):
        """The layout of the course the range belongs to, with the range mapped or not."""
        config = {k: v for k, v in self.config.items() if k != "practice_range" and (with_range or k != "practice_ground")}
        tags = ("range_tee", "range", "range_green")
        ids = ("way/-2", "way/-9", "way/-4")
        features = [f for f in self.features if with_range or
                    f["id"] not in ids and not any(f["properties"].get(k) in tags for k in ("tee", "fairway", "green"))]
        config["boundary_way"] = "1"
        return make_layout(config, {**self.collection, "features": features}, flat)

    def test_a_course_with_a_range_draws_it_as_training_does(self):
        course, training = self.course(), self.layout()
        own = training["practice_range"]["own_regions"]
        self.assertEqual([r for r in course["regions"] if r["id"] in own], [r for r in training["regions"] if r["id"] in own])
        self.assertIn("way/-9", own)
        self.assertNotIn("practice_range", course)

    def test_a_range_leaves_the_courses_holes_and_their_surfaces_alone(self):
        self.features[-2] = self.route(1, [[-40, 0], [-40, 110], [32, 142]])  # It starts 27 m from the practice tee.
        plain, course = self.course(with_range=False), self.course()
        self.assertEqual(course["holes"], plain["holes"])
        drawn = {r["id"]: r for r in course["regions"]}
        for region in plain["regions"]:
            self.assertEqual(drawn[region["id"]], region)

    def test_the_putting_green_is_not_the_green_of_a_hole_that_ends_beside_it(self):
        self.features[-2] = self.route(1, [[-5, -200], [-5, -90]])  # Its green is not mapped yet.
        self.assertEqual(self.course()["holes"], self.course(with_range=False)["holes"])

    def test_only_bare_horns_beside_the_range_are_left_out_on_a_course(self):
        horn = {"id": "bare/1", "surface": "bare", "outline_m": [[0, 0], [14, 3], [4, 8], [1, 30]]}
        far = {"id": "bare/2", "surface": "bare", "outline_m": [[500, 0], [514, 3], [504, 8], [501, 30]]}
        self.assertEqual(practice_range.without_horns([horn, far], _polygon(box(20, 0, 60, 40))), [far])


@unittest.skipUnless(ogr, "GDAL Python bindings are not installed")
class RecipeTests(unittest.TestCase):
    """Training and Club Campestre San Jose are built from one mapping of the range."""

    def test_both_maps_take_the_range_from_the_courses_own_edits(self):
        from prepare_course_site import load_recipe
        sites = Path(__file__).resolve().parents[3] / "Assets/Data/CourseDesign"
        course, training = (load_recipe(sites / f"{name}.json") for name in ("CampestreSanJose", "TrainingRange"))
        self.assertEqual(training["osm_edits"], course["osm_edits"])
        self.assertEqual(training["practice_ground"], course["practice_ground"])
        edits = [p.read_text(encoding="utf-8") for p in (sites / course["osm_edits"]).glob("*.osc")]
        for value in ("range_tee", "range_green"):
            self.assertEqual(sum(f'v="{value}"' in text for text in edits), 1, value)


if __name__ == "__main__":
    unittest.main()
