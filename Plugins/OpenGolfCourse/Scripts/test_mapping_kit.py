# SPDX-License-Identifier: MIT
import unittest

from mapping_kit import PROJECT, checklist, helpers, shown_path

LAYOUT = {"holes": [
    {"number": 1, "par": 4, "routing_m": [[0, 0], [100, 20], [300, 0]], "cup_m": [300, 0],
     "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "published_yards": {"Blue": 400, "Red": 330}},
    {"number": 2, "par": 3, "routing_m": [[400, 0], [550, 0]], "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}},
]}
CORRECTIONS = {"features": {"author/green/2": {"surface": "green", "outline_m": [[540, -5], [560, -5], [560, 5]]}}}


def lonlat(point):
    return [round(point[0] / 1000, 7), round(point[1] / 1000, 7)]


class HelperTests(unittest.TestCase):
    def setUp(self):
        self.names = {f["properties"]["name"]: f["geometry"] for f in helpers(LAYOUT, CORRECTIONS, lonlat)["features"]}

    def test_each_hole_shows_its_line_tees_and_cup(self):
        self.assertEqual(self.names["H1 line of play"]["type"], "LineString")
        self.assertEqual(self.names["H1 Red (now)"]["coordinates"], [0.04, 0.008])
        self.assertEqual(self.names["H2 cup"]["coordinates"], [0.55, 0.0])

    def test_estimates_are_closed_and_marked_not_to_trace(self):
        ring = self.names["estimate, do not trace: author/green/2"]["coordinates"][0]
        self.assertEqual(ring[0], ring[-1])


class ChecklistTests(unittest.TestCase):
    def test_names_the_helper_layer_by_its_path_in_the_project(self):
        helper = PROJECT / "Assets/Data/CourseDesign/Course/mapping/helpers.geojson"
        text = checklist("Club Course", LAYOUT, {"2": ["cup slope 4.0 %"]}, helper, lonlat)
        self.assertIn("`Assets/Data/CourseDesign/Course/mapping/helpers.geojson`", text)
        self.assertNotIn(str(PROJECT), text)

    def test_one_section_per_hole_with_its_links_and_notes(self):
        text = checklist("Club Course", LAYOUT, {"2": ["cup slope 4.0 %"]}, PROJECT / "helpers.geojson", lonlat)
        self.assertIn("### Hole 1 · par 4 · 400 yd", text)
        self.assertIn("### Hole 2 · par 3\n", text)
        self.assertIn("Review notes now: cup slope 4.0 %", text)
        self.assertIn("map=20.00/0.0/0.55&background=EsriWorldImagery", text)

    def test_the_tags_follow_the_project_standard(self):
        text = checklist("Club Course", LAYOUT, {}, PROJECT / "helpers.geojson", lonlat)
        for tag in ("tee=black", "tee=blue", "tee=white", "tee=red", "surface=sand", "bunker_type=fairway_bunker"):
            self.assertIn(tag, text)
        self.assertNotIn("gold", text.lower())

    def test_a_path_outside_the_project_stays_whole(self):
        self.assertTrue(shown_path(PROJECT.parent / "elsewhere.geojson").endswith("elsewhere.geojson"))


if __name__ == "__main__":
    unittest.main()
