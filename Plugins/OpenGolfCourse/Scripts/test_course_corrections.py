# SPDX-License-Identifier: MIT
import copy
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from course_corrections import apply, capture, features, load_json, read

LAYOUT = {
    "version": 1,
    "holes": [
        {"number": 1, "par": 4, "routing_m": [[0, 0], [100, 20], [300, 0]], "cup_m": [300, 0],
         "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "review": []},
        {"number": 2, "par": 3, "routing_m": [[400, 0], [550, 0]], "cup_m": [550, 0],
         "tees_m": {"Blue": [400, 0]}, "review": ["cup slope 4.0 %"]},
    ],
    "regions": [
        {"id": "way/1", "surface": "fairway", "outline_m": [[0, -10], [300, -10], [300, 10], [0, 10]]},
        {"id": "way/2", "surface": "green", "outline_m": [[290, -8], [310, -8], [310, 8], [290, 8]]},
    ],
    "water": [{"id": "way/9", "outline_m": [[0, 20], [50, 20], [50, 60], [0, 60]]}],
}


class ApplyTests(unittest.TestCase):
    def test_no_corrections_returns_an_equal_copy(self):
        result = apply(LAYOUT, None)
        self.assertEqual(result, LAYOUT)
        self.assertIsNot(result, LAYOUT)

    def test_the_source_layout_is_never_changed(self):
        before = copy.deepcopy(LAYOUT)
        apply(LAYOUT, {"holes": {"1": {"cup_m": [295, 2], "tees_m": {"Red": [50, 9]}}},
                       "regions": {"way/2": None}})
        self.assertEqual(LAYOUT, before)

    def test_hole_values_override_and_tee_sets_merge(self):
        result = apply(LAYOUT, {"holes": {"1": {"cup_m": [295, 2], "tees_m": {"Red": [50, 9]}}}})
        hole = result["holes"][0]
        self.assertEqual(hole["cup_m"], [295, 2])
        self.assertEqual(hole["tees_m"], {"Blue": [0, 0], "Red": [50, 9]})
        self.assertIn("corrected by author", hole["review"])

    def test_aim_points_replace_the_middle_of_the_route(self):
        result = apply(LAYOUT, {"holes": {"1": {"aim_m": [[120, 30], [200, 25]]}}})
        self.assertEqual(result["holes"][0]["routing_m"], [[0, 0], [120, 30], [200, 25], [300, 0]])

    def test_a_reviewed_hole_clears_its_review_notes(self):
        result = apply(LAYOUT, {"holes": {"2": {"reviewed": "Cup slope accepted from aerial"}}})
        self.assertEqual(result["holes"][1]["review"], ["corrected by author"])

    def test_regions_can_be_replaced_removed_or_added(self):
        outline = [[280, -9], [312, -9], [312, 9], [280, 9]]
        result = apply(LAYOUT, {"regions": {"way/2": {"surface": "green", "outline_m": outline}, "way/1": None,
                                            "author/1": {"surface": "bunker", "outline_m": [[50, 12], [60, 12], [55, 20]]}}})
        ids = [r["id"] for r in result["regions"]]
        self.assertEqual(ids, ["way/2", "author/1"])
        self.assertEqual(result["regions"][0]["outline_m"], outline)

    def test_a_lake_outline_is_replaced_removed_or_added(self):
        outline = [[0, 20], [55, 18], [60, 60], [0, 65], [-5, 40]]
        result = apply(LAYOUT, {"water": {"way/9": {"outline_m": outline, "reviewed": "traced over aerial imagery"}}})
        self.assertEqual(result["water"], [{"id": "way/9", "outline_m": outline}])
        self.assertEqual(apply(LAYOUT, {"water": {"way/9": None}})["water"], [])
        added = apply(LAYOUT, {"water": {"author/lake": {"outline_m": [[0, 0], [5, 0], [0, 5]]}}})["water"]
        self.assertEqual([lake["id"] for lake in added], ["way/9", "author/lake"])

    def test_a_lake_without_a_proper_outline_fails_clearly(self):
        with self.assertRaisesRegex(ValueError, "way/9 outline_m"):
            apply(LAYOUT, {"water": {"way/9": {"outline_m": [[0, 0], [1, 1]]}}})
        with self.assertRaisesRegex(ValueError, "Lake way/9"):
            apply(LAYOUT, {"water": {"way/9": [[0, 0], [1, 0], [0, 1]]}})

    def test_unknown_holes_and_bad_values_fail_clearly(self):
        with self.assertRaisesRegex(ValueError, "hole 19"):
            apply(LAYOUT, {"holes": {"19": {"cup_m": [0, 0]}}})
        with self.assertRaisesRegex(ValueError, "cup_m"):
            apply(LAYOUT, {"holes": {"1": {"cup_m": [0]}}})
        with self.assertRaisesRegex(ValueError, "surface"):
            apply(LAYOUT, {"regions": {"author/1": {"surface": "lava", "outline_m": [[0, 0], [1, 0], [0, 1]]}}})


class FeatureTests(unittest.TestCase):
    def test_features_are_surfaces_for_the_layout_to_clean_and_their_notes_stay_in_the_file(self):
        corrections = {"features": {"author/green/1": {"surface": "green", "outline_m": [[0, 0], [10, 0], [10, 10]],
                                                       "note": "estimate from the scorecard's green depth"}}}
        self.assertEqual(features(corrections), [{"id": "author/green/1", "surface": "green",
                                                  "outline_m": [[0.0, 0.0], [10.0, 0.0], [10.0, 10.0]]}])
        self.assertEqual(features(None), [])
        self.assertEqual(features({"holes": {}}), [])

    def test_a_bad_feature_fails_clearly(self):
        with self.assertRaisesRegex(ValueError, "surface"):
            features({"features": {"author/1": {"surface": "lava", "outline_m": [[0, 0], [1, 0], [0, 1]]}}})
        with self.assertRaisesRegex(ValueError, "outline_m"):
            features({"features": {"author/1": {"surface": "green", "outline_m": [[0, 0], [1, 0]]}}})
        with self.assertRaisesRegex(ValueError, "features"):
            features({"features": [{"surface": "green"}]})


class ReadTests(unittest.TestCase):
    def test_the_file_named_by_the_recipe_is_read(self):
        with TemporaryDirectory() as folder:
            path = Path(folder) / "corrections.json"
            path.write_text(json.dumps({"holes": {"2": {"cup_m": [1, 2]}}}), encoding="utf-8")
            self.assertEqual(read({"corrections": str(path)}), {"holes": {"2": {"cup_m": [1, 2]}}})

    def test_no_corrections_until_the_recipe_names_a_written_file(self):
        with TemporaryDirectory() as folder:
            self.assertIsNone(read({}))
            self.assertIsNone(read({"corrections": str(Path(folder) / "corrections.json")}))

    def test_a_recipe_is_read_as_utf8_whatever_the_system_code_page(self):
        # Written as UTF-8 without escapes, as an editor saves it; Windows' default code page would read "JosÃ©".
        with TemporaryDirectory() as folder:
            path = Path(folder) / "Course.json"
            path.write_bytes('{"location": "San José del Cabo"}'.encode("utf-8"))
            self.assertEqual(load_json(path)["location"], "San José del Cabo")


class CaptureTests(unittest.TestCase):
    def test_lake_corrections_survive_a_capture(self):
        holes = [{"number": 1, "cup_m": [300, 0], "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "aim_m": [[100, 20]]},
                 {"number": 2, "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]
        water = {"way/9": {"outline_m": [[0, 20], [55, 18], [60, 60]], "reviewed": "traced"}}
        self.assertEqual(capture(LAYOUT, holes, LAYOUT["regions"], {"water": water})["water"], water)

    def test_only_changes_beyond_five_centimetres_are_kept(self):
        holes = [{"number": 1, "cup_m": [300.01, 0], "tees_m": {"Blue": [0, 0], "Red": [45, 8]}, "aim_m": [[100, 20]]},
                 {"number": 2, "cup_m": [552, 1], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]
        self.assertEqual(capture(LAYOUT, holes, LAYOUT["regions"]),
                         {"holes": {"1": {"tees_m": {"Red": [45, 8]}}, "2": {"cup_m": [552, 1]}}, "regions": {}})

    def test_changed_aim_and_region_outlines_are_kept(self):
        moved = [dict(LAYOUT["regions"][0]), dict(LAYOUT["regions"][1], outline_m=[[289, -8], [310, -8], [310, 8], [290, 8]])]
        holes = [{"number": 1, "cup_m": [300, 0], "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "aim_m": [[110, 25]]},
                 {"number": 2, "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]
        result = capture(LAYOUT, holes, moved)
        self.assertEqual(result["holes"], {"1": {"aim_m": [[110, 25]]}})
        self.assertEqual(list(result["regions"]), ["way/2"])

    def test_mapped_rough_and_bare_ground_are_never_corrections(self):
        rough = {"id": "way/7", "surface": "rough", "outline_m": [[0, -30], [320, -30], [320, 30], [0, 30]]}
        bare = {"id": "bare/1", "surface": "bare", "outline_m": [[-20, -50], [340, -50], [340, 50], [-20, 50]]}
        layout = dict(LAYOUT, regions=[bare, rough] + LAYOUT["regions"])
        holes = [{"number": 1, "cup_m": [300, 0], "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "aim_m": []},
                 {"number": 2, "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]
        moved = dict(rough, outline_m=[[0, -40], [320, -40], [320, 40], [0, 40]])
        self.assertEqual(capture(layout, holes, [moved] + LAYOUT["regions"])["regions"], {}, "moved, and bare/1 gone")

    def test_existing_corrections_are_kept_when_capturing_again(self):
        holes = [{"number": 1, "cup_m": [300, 0], "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "aim_m": [[100, 20]]},
                 {"number": 2, "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]
        previous = {"holes": {"2": {"reviewed": "Checked on aerial"}}, "attribution": "x"}
        result = capture(LAYOUT, holes, LAYOUT["regions"], previous)
        self.assertEqual(result["holes"], {"2": {"reviewed": "Checked on aerial"}})
        self.assertEqual(result["attribution"], "x")



PROPERTY = [[-50, -50], [650, -50], [650, 50], [-50, 50]]
BOUNDED = dict(LAYOUT, out_of_bounds=[{"id": "Property", "holes": [], "side": "in", "outline_m": PROPERTY},
                                      {"id": "Hole1Edge", "holes": [1], "side": "in", "outline_m": [[-20, -30], [320, -30], [320, 30], [-20, 30]]}])
UNMOVED_HOLES = [{"number": 1, "cup_m": [300, 0], "tees_m": {"Blue": [0, 0], "Red": [40, 8]}, "aim_m": [[100, 20]]},
                 {"number": 2, "cup_m": [550, 0], "tees_m": {"Blue": [400, 0]}, "aim_m": []}]


class OutOfBoundsTests(unittest.TestCase):
    def test_a_line_keeps_what_its_correction_leaves_out(self):
        result = apply(BOUNDED, {"out_of_bounds": {"Hole1Edge": {"holes": [1, 2]}}})
        edge = result["out_of_bounds"][1]
        self.assertEqual(edge["holes"], [1, 2])
        self.assertEqual(edge["outline_m"], BOUNDED["out_of_bounds"][1]["outline_m"])
        self.assertEqual(edge["side"], "in")

    def test_lines_can_be_replaced_removed_or_added(self):
        plot = [[100, 30], [120, 30], [120, 45], [100, 45]]
        result = apply(BOUNDED, {"out_of_bounds": {"Property": {"outline_m": [[-60, -50], [650, -50], [650, 50], [-60, 50]]},
                                                   "Hole1Edge": None, "HousePlot": {"outline_m": plot, "side": "out"}}})
        self.assertEqual([ln["id"] for ln in result["out_of_bounds"]], ["Property", "HousePlot"])
        self.assertEqual(result["out_of_bounds"][0]["outline_m"][0], [-60.0, -50.0])
        self.assertEqual(result["out_of_bounds"][1], {"id": "HousePlot", "holes": [], "side": "out", "outline_m": plot})

    def test_a_layout_without_lines_gets_none(self):
        self.assertNotIn("out_of_bounds", apply(LAYOUT, {"holes": {}}))

    def test_a_bad_line_fails_clearly(self):
        with self.assertRaisesRegex(ValueError, "at least 3 points"):
            apply(BOUNDED, {"out_of_bounds": {"Extra": {"outline_m": [[0, 0], [1, 1]]}}})
        with self.assertRaisesRegex(ValueError, "side"):
            apply(BOUNDED, {"out_of_bounds": {"Property": {"side": "left"}}})
        with self.assertRaisesRegex(ValueError, "hole numbers"):
            apply(BOUNDED, {"out_of_bounds": {"Property": {"holes": [0]}}})
        with self.assertRaisesRegex(ValueError, "PascalCase"):
            apply(BOUNDED, {"out_of_bounds": {"house plot": {"outline_m": PROPERTY}}})

    def test_only_moved_lines_are_captured(self):
        placed = [dict(BOUNDED["out_of_bounds"][0], outline_m=[[-50.01, -50], *PROPERTY[1:]]),
                  dict(BOUNDED["out_of_bounds"][1], outline_m=[[-25, -30], [320, -30], [320, 30], [-20, 30]])]
        result = capture(BOUNDED, UNMOVED_HOLES, BOUNDED["regions"], None, placed)
        self.assertEqual(result["out_of_bounds"], {"Hole1Edge": {"outline_m": [[-25, -30], [320, -30], [320, 30], [-20, 30]]}})

    def test_deleted_added_and_rescoped_lines_are_captured(self):
        plot = [[100, 30], [120, 30], [120, 45], [100, 45]]
        placed = [dict(BOUNDED["out_of_bounds"][0], holes=[2]),
                  {"id": "HousePlot", "holes": [], "side": "out", "outline_m": plot}]
        result = capture(BOUNDED, UNMOVED_HOLES, BOUNDED["regions"], None, placed)
        self.assertEqual(result["out_of_bounds"], {"Hole1Edge": None, "Property": {"holes": [2]},
                                                   "HousePlot": {"outline_m": plot, "holes": [], "side": "out"}})
        self.assertEqual([ln["id"] for ln in apply(BOUNDED, result)["out_of_bounds"]], ["Property", "HousePlot"])

    def test_unchanged_lines_leave_no_section_and_unread_lines_keep_the_saved_ones(self):
        unchanged = capture(BOUNDED, UNMOVED_HOLES, BOUNDED["regions"], None, BOUNDED["out_of_bounds"])
        self.assertNotIn("out_of_bounds", unchanged)
        saved = {"out_of_bounds": {"Hole1Edge": None}}
        self.assertEqual(capture(BOUNDED, UNMOVED_HOLES, BOUNDED["regions"], saved)["out_of_bounds"], saved["out_of_bounds"])


if __name__ == "__main__":
    unittest.main()
