# SPDX-License-Identifier: MIT
import json
import math
from pathlib import Path
import tempfile
import unittest

from course_bounds import lines, out_of_bounds, refresh, refreshed, simplify_ring

PROPERTY = [[0, 0], [400, 0], [400, 200], [0, 200]]


def lonlat(points):
    # A stand-in for the site's projection: the tests give their outlines in metres already.
    return [list(p) for p in points]


class LinesTests(unittest.TestCase):
    def test_a_recipe_without_lines_gives_none(self):
        self.assertEqual(lines({}, lonlat, PROPERTY), [])

    def test_lines_follow_the_course_boundary_or_their_own_outline(self):
        config = {"out_of_bounds": [{"id": "Property", "from": "course_boundary"},
                                    {"id": "Hole17Edge", "outline_lonlat": [[50, 50], [350, 50], [350, 150], [50, 150]], "holes": [17]},
                                    {"id": "HousePlot", "outline_lonlat": [[10, 10], [30, 10], [30, 30]], "side": "out"}]}
        result = lines(config, lonlat, PROPERTY)
        self.assertEqual([ln["id"] for ln in result], ["Property", "Hole17Edge", "HousePlot"])
        self.assertEqual(result[0], {"id": "Property", "holes": [], "side": "in", "outline_m": [[float(x), float(y)] for x, y in PROPERTY]})
        self.assertEqual(result[1]["holes"], [17])
        self.assertEqual(result[2]["side"], "out")

    def test_bad_recipes_fail_clearly(self):
        with self.assertRaisesRegex(ValueError, "does not have"):
            lines({"out_of_bounds": [{"id": "Property", "from": "course_boundary"}]}, lonlat, [])
        with self.assertRaisesRegex(ValueError, "its own PascalCase id"):
            lines({"out_of_bounds": [{"id": "A", "from": "course_boundary"}, {"id": "A", "from": "course_boundary"}]}, lonlat, PROPERTY)
        with self.assertRaisesRegex(ValueError, "outline_lonlat"):
            lines({"out_of_bounds": [{"id": "Edge", "from": "somewhere"}]}, lonlat, PROPERTY)
        with self.assertRaisesRegex(ValueError, "hole numbers"):
            lines({"out_of_bounds": [{"id": "Edge", "from": "course_boundary", "holes": "17"}]}, lonlat, PROPERTY)

    def test_a_surveyed_line_drops_points_that_add_no_shape(self):
        # 1 m apart along each side, with a 0.2 m wobble: only the corners carry shape.
        dense = [[x, 0.2 * (x % 2)] for x in range(0, 400)] + [[400, y] for y in range(0, 200)]
        dense += [[x, 200] for x in range(400, 0, -1)] + [[0, y] for y in range(200, 0, -1)]
        result = lines({"out_of_bounds": [{"id": "Property", "from": "course_boundary"}]}, lonlat, dense)[0]["outline_m"]
        self.assertLessEqual(len(result), 6)
        self.assertTrue(all(any(math.dist(c, p) < 0.5 for p in result) for c in PROPERTY))


class SimplifyTests(unittest.TestCase):
    def test_a_closing_point_and_repeats_are_dropped(self):
        self.assertEqual(simplify_ring(PROPERTY + [PROPERTY[0]]), PROPERTY)
        self.assertEqual(simplify_ring([[0, 0], [0, 0], [10, 0], [10, 10]]), [[0, 0], [10, 0], [10, 10]])

    def test_a_shape_beyond_the_tolerance_is_kept(self):
        notch = [[0, 0], [100, 0], [100, 50], [60, 50], [50, 45], [40, 50], [0, 50]]
        self.assertEqual(simplify_ring(notch, 1.0), notch)
        self.assertNotIn([50, 45], simplify_ring(notch, 10.0))


class RuleTests(unittest.TestCase):
    LINES = [{"id": "Property", "holes": [], "side": "in", "outline_m": PROPERTY},
             {"id": "Hole17Edge", "holes": [17], "side": "in", "outline_m": [[50, 50], [350, 50], [350, 150], [50, 150]]},
             {"id": "HousePlot", "holes": [], "side": "out", "outline_m": [[10, 10], [30, 10], [30, 30], [10, 30]]}]

    def test_the_whole_ball_must_be_past_a_line(self):
        self.assertFalse(out_of_bounds(self.LINES, 3, [200, 100], 0.021))
        self.assertFalse(out_of_bounds(self.LINES, 3, [400.01, 100], 0.021))
        self.assertTrue(out_of_bounds(self.LINES, 3, [400.03, 100], 0.021))

    def test_a_holes_own_line_is_played_on_it_alone(self):
        self.assertTrue(out_of_bounds(self.LINES, 17, [20, 100], 0.021))
        self.assertFalse(out_of_bounds(self.LINES, 3, [20, 100], 0.021))

    def test_inside_an_out_of_bounds_plot_is_out(self):
        self.assertTrue(out_of_bounds(self.LINES, 3, [20, 20], 0.021))
        self.assertFalse(out_of_bounds(self.LINES, 3, [40, 20], 0.021))

    def test_no_line_played_gives_no_ruling(self):
        self.assertIsNone(out_of_bounds([self.LINES[1]], 3, [0, 0]))


class RefreshTests(unittest.TestCase):
    LAYOUT = {"version": 2, "boundary_m": PROPERTY, "holes": [], "play_area_m": [[-1, -1], [401, -1], [401, 201]],
              "elevation_m": 263.0}
    RECIPE = {"out_of_bounds": [{"id": "Property", "from": "course_boundary"}]}

    def test_lines_go_where_the_prepare_step_writes_them_and_nothing_else_changes(self):
        result = refreshed(self.RECIPE, self.LAYOUT)
        self.assertEqual(list(result), ["version", "boundary_m", "holes", "play_area_m", "out_of_bounds", "elevation_m"])
        self.assertEqual(result["out_of_bounds"], lines(self.RECIPE, lonlat, PROPERTY))
        self.assertEqual({k: v for k, v in result.items() if k != "out_of_bounds"}, self.LAYOUT)

    def test_a_recipe_without_lines_drops_stale_ones(self):
        stale = {**self.LAYOUT, "out_of_bounds": [{"id": "Old", "holes": [], "side": "in", "outline_m": PROPERTY}]}
        self.assertNotIn("out_of_bounds", refreshed({}, stale))

    def test_lines_that_need_projection_or_a_course_boundary_are_refused(self):
        with self.assertRaisesRegex(ValueError, "prepare the site again"):
            refreshed({**self.RECIPE, "trial_boundary_lonlat": [[0, 0], [1, 0], [1, 1]]}, self.LAYOUT)
        with self.assertRaisesRegex(ValueError, "Edge"):
            refreshed({"out_of_bounds": [{"id": "Edge", "outline_lonlat": [[0, 0], [1, 0], [1, 1]]}]}, self.LAYOUT)

    def test_refresh_rewrites_the_layout_beside_the_recipe_compactly(self):
        with tempfile.TemporaryDirectory() as folder:
            recipe = Path(folder) / "Course.json"
            recipe.write_text(json.dumps(self.RECIPE), encoding="utf-8")
            (Path(folder) / "Course").mkdir()
            target = Path(folder) / "Course" / "source_layout.json"
            target.write_text(json.dumps(self.LAYOUT), encoding="utf-8")
            self.assertEqual(refresh(recipe), target)
            self.assertEqual(target.read_text(encoding="utf-8"), json.dumps(refreshed(self.RECIPE, self.LAYOUT)))
            self.assertEqual(sorted(p.name for p in target.parent.iterdir()), ["source_layout.json"])


if __name__ == "__main__":
    unittest.main()
