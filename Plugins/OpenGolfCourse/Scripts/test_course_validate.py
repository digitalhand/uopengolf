# SPDX-License-Identifier: MIT
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import unittest

import course_validate as validate

HERE = Path(__file__).resolve().parent
RECIPES = HERE.parents[2] / "Assets/Data/CourseDesign"
YARDS = {"Black": [400, 180], "Blue": [380, 165], "White": [350, 150], "Red": [300, 120]}


def recipe(**changes):
    return {"name": "Two Holes", "hole_count": 2, "par": [4, 3], "tee_yards": YARDS, **changes}


def yards(**changes):
    return {**YARDS, **changes}


class RecipeTest(unittest.TestCase):
    def errors(self, **changes):
        return validate.recipe_problems(recipe(**changes))[0]

    def warnings(self, **changes):
        return validate.recipe_problems(recipe(**changes))[1]

    def test_a_complete_card_has_no_problems(self):
        self.assertEqual(validate.recipe_problems(recipe()), ([], []))

    def test_a_missing_tee_set_is_an_error(self):
        [error] = self.errors(tee_yards={k: v for k, v in YARDS.items() if k != "White"})
        self.assertIn("White", error)

    def test_an_extra_card_set_is_an_error(self):
        [error] = self.errors(tee_yards=yards(Gold=[390, 170]))
        self.assertIn("Gold", error)

    def test_sets_out_of_rank_order_are_an_error(self):
        # The game numbers the sets by their order on the first hole.
        [error] = self.errors(tee_yards={k: YARDS[k] for k in ("Red", "White", "Blue", "Black")})
        self.assertIn("Black, Blue, White, Red", error)

    def test_a_set_without_a_yardage_for_every_hole_is_an_error(self):
        [error] = self.errors(tee_yards=yards(Red=[300]))
        self.assertIn("Red", error)
        self.assertIn("1", error)

    def test_a_card_without_a_par_for_every_hole_is_an_error(self):
        [error] = self.errors(par=[4])
        self.assertIn("par", error)

    def test_a_trial_course_counts_its_source_holes(self):
        self.assertEqual(self.errors(hole_count=18, source_holes=[4, 7]), [])

    def test_a_shorter_set_listed_as_longer_names_its_hole(self):
        [error] = self.errors(hole_count=18, source_holes=[4, 7], tee_yards=yards(Blue=[380, 140]))
        self.assertIn("Hole 7", error)
        self.assertIn("Blue", error)
        self.assertIn("White", error)

    def test_equal_yardages_are_a_warning(self):
        changes = {"tee_yards": yards(Blue=[350, 165])}
        self.assertEqual(self.errors(**changes), [])
        [warning] = self.warnings(**changes)
        self.assertIn("Hole 1", warning)

    def test_an_unusually_large_step_is_a_warning(self):
        changes = {"tee_yards": yards(Red=[350 - validate.LARGE_STEP_YARDS, 120])}
        self.assertEqual(self.errors(**changes), [])
        [warning] = self.warnings(**changes)
        self.assertIn(str(validate.LARGE_STEP_YARDS), warning)
        self.assertEqual(self.warnings(tee_yards=yards(Red=[351 - validate.LARGE_STEP_YARDS, 120])), [])


class EditsTest(unittest.TestCase):
    """The mapping conventions of AGENTS.md, on the recipe's local iD edits."""

    def problems(self, *files):
        with TemporaryDirectory() as scratch:
            paths = []
            for index, body in enumerate(files):
                paths.append(Path(scratch) / f"hole_{index + 1:02d}.osc")
                paths[-1].write_text(f'<osmChange version="0.6">{body}</osmChange>', encoding="utf-8")
            return validate.edit_problems(paths)[0]

    @staticmethod
    def way(number, **tags):
        return (f'<create><way id="{number}">' + "".join(f'<tag k="{k}" v="{v}"/>' for k, v in tags.items()) + "</way></create>")

    def test_well_tagged_edits_have_no_problems(self):
        self.assertEqual(self.problems(
            self.way(-1, golf="bunker", surface="sand", bunker_type="greenside_bunker") +
            self.way(-2, golf="tee", tee="black") + self.way(-3, golf="tee", tee="blue;white") +
            self.way(-4, golf="tee", tee="range_tee") + self.way(-5, golf="fairway") + self.way(-6, highway="path")), [])

    def test_a_bunker_needs_its_sand_and_its_kind(self):
        for tags in ({"bunker_type": "fairway_bunker"}, {"surface": "sand"}, {"surface": "sand", "bunker_type": "pot"}):
            with self.subTest(tags=tags):
                [error] = self.problems(self.way(-7, golf="bunker", **tags))
                self.assertIn("hole_01.osc", error)
                self.assertIn("way/-7", error)

    def test_a_tee_box_names_one_of_the_four_sets(self):
        for tags in ({}, {"tee": "gold"}, {"tee": "blue;gold"}):
            with self.subTest(tags=tags):
                [error] = self.problems(self.way(-8, golf="tee", **tags))
                self.assertIn("way/-8", error)

    def test_a_multipolygon_fairway_keeps_its_tags_off_its_outer_way(self):
        relation = ('<create><relation id="-9"><member type="way" ref="-10" role="outer"/><member type="way" ref="-11" role="inner"/>'
                    '<tag k="type" v="multipolygon"/><tag k="golf" v="fairway"/></relation></create>')
        self.assertEqual(self.problems(self.way(-10) + self.way(-11, golf="green") + relation), [])
        [error] = self.problems(self.way(-10, golf="fairway") + relation)
        self.assertIn("way/-10", error)

    def test_a_later_file_corrects_or_deletes_what_an_earlier_one_left(self):
        bad = '<modify><way id="55"><tag k="golf" v="tee"/><tag k="tee" v="gold"/></way></modify>'
        self.assertEqual(self.problems(bad, bad.replace("gold", "red")), [])
        self.assertEqual(self.problems(bad, '<delete><way id="55"/></delete>'), [])

    def test_new_elements_of_two_files_with_the_same_number_are_both_checked(self):
        errors = self.problems(self.way(-1, golf="tee", tee="gold"), self.way(-1, golf="tee", tee="red"))
        self.assertEqual(len(errors), 1)


class IslandTest(unittest.TestCase):
    """An island in a fairway is drawn only as what is mapped in it."""

    @staticmethod
    def square(x, y, half):
        return [[x - half, y - half], [x + half, y - half], [x + half, y + half], [x - half, y + half], [x - half, y - half]]

    def warnings(self, *others):
        fairway = {"id": "relation/1", "properties": {"kind": "fairway"},
                   "geometry": {"type": "Polygon", "coordinates": [self.square(0, 0, 10), self.square(4, 4, 2)]}}
        boundary = {"id": "way/9", "properties": {"kind": "course_boundary"},
                    "geometry": {"type": "Polygon", "coordinates": [self.square(0, 0, 90)]}}
        route = {"id": "way/8", "properties": {"kind": "hole"}, "geometry": {"type": "LineString", "coordinates": [[-9, 4], [4, 4]]}}
        return validate.map_problems({"features": [fairway, boundary, route, *others]})[1]

    def surface(self, *square, kind="green"):
        return {"id": "way/2", "properties": {"kind": kind}, "geometry": {"type": "Polygon", "coordinates": [self.square(*square)]}}

    def test_an_island_nothing_is_mapped_in_is_a_warning(self):
        for others in ((), (self.surface(-4, -4, 2),)):
            [warning] = self.warnings(*others)
            self.assertIn("relation/1", warning)

    def test_an_island_that_is_a_green_a_bunker_or_water_is_not(self):
        for kind in ("green", "bunker", "water"):
            self.assertEqual(self.warnings(self.surface(4, 4, 2, kind=kind)), [])


class BuildTest(unittest.TestCase):
    """What build_course.py checks before it creates anything."""

    @staticmethod
    def layout(**changes):
        hole = {"number": 1, "published_yards": {"Black": 400, "Blue": 380, "White": 350, "Red": 300},
                "tees_m": {"Black": [0, 0], "Blue": [5, 0], "White": [10, 0], "Red": [20, 0]}, "cup_m": [300, 0],
                "routing_m": [[0, 0], [300, 0]]}
        return {"holes": [{**hole, **changes}]}

    def test_a_ready_course_has_no_problems(self):
        self.assertEqual(validate.build_problems(self.layout(), ["/A/B"], [], lambda _: True), ([], []))

    def test_a_set_without_a_tee_names_its_hole(self):
        [error] = validate.build_problems(self.layout(tees_m={"Black": [0, 0], "Blue": [5, 0], "White": [10, 0]}),
                                          [], [], lambda _: True)[0]
        self.assertIn("Hole 1", error)
        self.assertIn("Red", error)

    def test_a_practice_range_has_no_holes_to_check(self):
        self.assertEqual(validate.build_problems({"holes": [], "practice_range": {}}, [], [], lambda _: True), ([], []))

    def test_missing_assets_and_field_files_are_named(self):
        errors = validate.build_problems(self.layout(), ["/A/Here", "/A/Gone"], ["course-field.json"], lambda p: p == "/A/Here")[0]
        self.assertEqual(len(errors), 2)
        self.assertIn("/A/Gone", errors[0])
        self.assertNotIn("/A/Here", errors[0])
        self.assertIn("course-field.json", errors[1])

    def test_the_build_checks_before_it_creates_the_level(self):
        # A build that fails after new_level leaves files that make the next one refuse the folder.
        build = (HERE / "build_course.py").read_text(encoding="utf-8")
        body = build[build.index("def build("):]
        self.assertLess(body.index("course_validate.build_problems("), body.index("level.new_level("))
        self.assertLess(body.index("course_validate.recipe_problems("), body.index("level.new_level("))


class RequireValidTest(unittest.TestCase):
    def test_every_error_is_reported_at_once(self):
        with self.assertRaises(ValueError) as raised:
            validate.require_valid((["first"], []), (["second"], []), log=lambda _: None)
        self.assertIn("first", str(raised.exception))
        self.assertIn("second", str(raised.exception))

    def test_warnings_are_logged_and_let_the_course_through(self):
        logged = []
        validate.require_valid(([], ["odd yardage"]), log=logged.append)
        self.assertEqual(len(logged), 1)
        self.assertIn("odd yardage", logged[0])


class CommittedCoursesTest(unittest.TestCase):
    def test_the_committed_recipes_and_edits_have_no_errors(self):
        for path in sorted(RECIPES.glob("*.json")):
            with self.subTest(course=path.stem):
                own = json.loads(path.read_text(encoding="utf-8"))
                base = json.loads((RECIPES / own["extends"]).read_text(encoding="utf-8")) if "extends" in own else {}
                merged = {**base, **own}
                self.assertEqual(validate.recipe_problems(merged)[0], [])
                folders = merged.get("osm_edits") or []
                for folder in [folders] if isinstance(folders, str) else folders:
                    self.assertEqual(validate.edit_problems(sorted((RECIPES / folder).glob("*.osc")))[0], [])


if __name__ == "__main__":
    unittest.main()


class DestinationTest(unittest.TestCase):
    ROOT, TILES = "/Club/Course", "/Club/Course/Generated/Tiles"

    def test_an_empty_destination_has_no_problems(self):
        self.assertEqual(validate.destination_problems([], self.ROOT, self.TILES), [])

    def test_ground_squares_may_stay_for_reuse(self):
        squares = [f"{self.TILES}/Tile_0_0_{'A' * 32}/SM_Rough_Tile_0_0.SM_Rough_Tile_0_0"]
        self.assertEqual(validate.destination_problems(squares, self.ROOT, self.TILES), [])

    def test_anything_else_is_refused(self):
        held = [f"{self.ROOT}/L_Club.L_Club", f"{self.ROOT}/Generated/TilesOld/SM_X.SM_X"]
        problems = validate.destination_problems(held, self.ROOT, self.TILES)
        self.assertEqual(len(problems), 1)
        self.assertIn("2 assets", problems[0])
        self.assertIn("L_Club", problems[0])
