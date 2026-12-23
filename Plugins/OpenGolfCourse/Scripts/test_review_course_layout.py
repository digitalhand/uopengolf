# SPDX-License-Identifier: MIT
import unittest

try:
    from osgeo import ogr
    import PIL  # noqa: F401
except ImportError:  # The review needs GDAL's Python bindings and Pillow.
    ogr = None

if ogr:
    import numpy as np

    from ground_grid import GroundGrid
    from review_course_layout import Picture, hillshade, hole_checks, range_checks


def box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


class FlatGround:
    @staticmethod
    def slope(_x, _y):
        return 0.0


@unittest.skipUnless(ogr, "GDAL Python bindings and Pillow are not installed")
class HoleCheckTests(unittest.TestCase):
    LAYOUT = {"boundary_m": box(-100, -100, 100, 400), "water": [], "regions": [
        {"id": "way/1", "surface": "fairway", "outline_m": box(-20, -10, 20, 300)},
        {"id": "tee/1/Blue", "surface": "tee", "outline_m": box(-3, -5, 3, 5)},
        {"id": "way/2", "surface": "green", "outline_m": box(-15, 270, 15, 300)}]}

    def hole(self, tees):
        return {"number": 1, "cup_m": [0, 285], "tees_m": tees, "published_yards": {"Blue": 312, "Red": 280},
                "routing_m": [[0, 0], [0, 285]], "review": []}

    def test_a_hole_with_every_tee_on_a_pad_passes(self):
        self.assertEqual(hole_checks(self.LAYOUT, self.hole({"Blue": [0, 0]}), FlatGround), [])

    def test_a_tee_off_its_pad_is_reported(self):
        problems = hole_checks(self.LAYOUT, self.hole({"Blue": [0, 0], "Red": [0, 40]}), FlatGround)
        self.assertEqual(problems, ["Red tee is on fairway, not a tee pad"])

    def test_a_pad_reaching_into_a_lake_is_reported_though_its_tee_is_dry(self):
        layout = {**self.LAYOUT, "water": [{"id": "way/9", "outline_m": box(2, -20, 40, 20)}]}
        self.assertEqual(hole_checks(layout, self.hole({"Blue": [0, 0]}), FlatGround), ["Blue tee pad reaches the water"])

    def test_a_pad_made_far_off_the_line_of_play_is_reported_but_a_mapped_tee_box_is_not(self):
        made = {**self.LAYOUT, "regions": self.LAYOUT["regions"] + [
            {"id": "tee/1/Red", "surface": "tee", "outline_m": box(22, 25, 28, 35)}]}
        problems = hole_checks(made, self.hole({"Blue": [0, 0], "Red": [25, 30]}), FlatGround)
        self.assertEqual(problems, ["Red tee 25 m off the line of play"])
        mapped = {**self.LAYOUT, "regions": self.LAYOUT["regions"] + [
            {"id": "way/7", "surface": "tee", "outline_m": box(22, 25, 28, 35)}]}
        self.assertEqual(hole_checks(mapped, self.hole({"Blue": [0, 0], "Red": [25, 30]}), FlatGround), [])


@unittest.skipUnless(ogr, "GDAL Python bindings and Pillow are not installed")
class RangeCheckTests(unittest.TestCase):
    """A practice range is checked as a hole is: where its tee and cup stand, and that a putt can stop on its green."""

    class Ground:
        def __init__(self, green_slope=0.0175, tee_slope=0.01):
            self.green_slope, self.tee_slope = green_slope, tee_slope

        def slope(self, _x, y):
            return self.green_slope if y < -45 else self.tee_slope

    def layout(self, **changes):
        return {"boundary_m": box(-100, -100, 400, 100), "water": [], "holes": [], "regions": [
            {"id": "way/1", "surface": "fairway", "outline_m": box(-20, -40, 240, 40)},
            {"id": "way/2", "surface": "tee", "outline_m": box(-12, -30, 12, 30)},
            {"id": "way/3", "surface": "green", "outline_m": box(-20, -68, 10, -50)}],
            "practice_range": {"tee_m": [0, 0], "target_m": [240, 0], "cup_m": [-12, -58], "review": [],
                               "parts": {"tee": "way/2", "fairway": "way/1", "green": "way/3"}, **changes}}

    def test_a_tee_on_its_turf_and_a_cup_on_a_gentle_green_pass(self):
        self.assertEqual(range_checks(self.layout(), self.Ground()), [])

    def test_a_tee_off_the_tee_turf_is_reported(self):
        self.assertEqual(range_checks(self.layout(tee_m=[20, 0]), self.Ground()), ["the tee is on fairway, not the range tee"])

    def test_a_cup_off_the_green_is_reported(self):
        self.assertEqual(range_checks(self.layout(cup_m=[0, -45]), self.Ground()), ["the cup is not on the practice green"])

    def test_a_green_too_steep_to_putt_on_is_reported(self):
        self.assertEqual(range_checks(self.layout(), self.Ground(green_slope=0.12)),
                         ["the practice green slopes 12.0 %: a putt does not stop"])


@unittest.skipUnless(ogr, "GDAL Python bindings and Pillow are not installed")
class HillshadeTests(unittest.TestCase):
    ORIGIN = [1000.0, 5000.0, 0.0]

    def ground(self):
        # A north-south ridge along column 10: the west side faces the north-west light, the east side looks away.
        samples = np.array([[-abs(c - 10) * 2.0 for c in range(21)] for _ in range(12)])
        samples[0, 0] = np.nan
        return GroundGrid(samples, -15.0, 8.0, 1.5)

    def test_the_picture_lines_up_with_the_grid(self):
        image, georeference = hillshade(self.ground(), self.ORIGIN)
        self.assertEqual(image.size, (21, 12))
        self.assertEqual(georeference["size"], [21, 12])
        self.assertEqual(georeference["bounds_m"], [984.25, 4990.75, 1015.75, 5008.75])
        picture = Picture(image, georeference, self.ORIGIN, [[-15.0, 8.0]])
        self.assertEqual(picture.pixel(-15.0, 8.0), (0.5, 0.5))  # The first sample's centre.

    def test_coarse_relief_may_be_enlarged_but_an_aerial_is_not(self):
        image, georeference = hillshade(self.ground(), self.ORIGIN)
        self.assertEqual(Picture(image, georeference, self.ORIGIN, [[-15.0, 8.0]]).scale, 1.0)
        self.assertEqual(Picture(image, georeference, self.ORIGIN, [[-15.0, 8.0]], max_scale=4).scale, 4)

    def test_slopes_facing_the_light_are_brighter_and_missing_ground_is_dark(self):
        image, _ = hillshade(self.ground(), self.ORIGIN)
        lit, shaded = image.getpixel((5, 6)), image.getpixel((15, 6))
        self.assertEqual(image.mode, "RGB")
        self.assertGreater(lit[0], shaded[0] + 50)
        self.assertEqual(image.getpixel((0, 0)), (0, 0, 0))


if __name__ == "__main__":
    unittest.main()
