# SPDX-License-Identifier: MIT
"""Docs/CourseDesign/map_building_standard.md must match the code it names, and its Training rows must match Training.

The modules are read as source, not imported, so build_course.py (which needs Unreal) can be checked too.
"""
import ast
import re
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
DOC = PROJECT / "Docs/CourseDesign/map_building_standard.md"
SOURCES = {"course_layout": HERE / "course_layout.py", "build_course": HERE / "build_course.py"}
TRAINING = PROJECT / "Plugins/OpenGolfSavanna/Scripts/savanna_hole.py"
# The standard's constant and the Training hole's constant it copies.
TRAINING_PAIRS = {"FAIRWAY_FRINGE_GAP_M": "FAIRWAY_GAP_M", "FRINGE_CLEARANCE_M": "MIN_BUNKER_CLEARANCE_M"}
CODE = re.compile(r"^(?P<module>\w+)\.(?P<name>\w+)(?:\['(?P<key>\w+)'\])?$")


def constants(path):
    """Top-level NAME = literal assignments of a Python file."""
    values = {}
    for node in ast.parse(path.read_text()).body:
        if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name):
            try:
                values[node.targets[0].id] = ast.literal_eval(node.value)
            except ValueError:
                pass
    return values


def rows(text):
    """(rule, code, value) for each row of the Numbers table."""
    section = text.split("## Numbers", 1)[1].split("\n## ", 1)[0]
    lines = [line for line in section.splitlines() if line.startswith("|")][2:]
    cells = [[cell.strip() for cell in line.strip("|").split("|")] for line in lines]
    return [(rule, code.strip("`"), value.strip("`")) for rule, _, code, value in cells]


def resolve(code):
    match = CODE.match(code)
    if not match:
        raise ValueError(f"{code} is not module.NAME or module.NAME['key']")
    value = constants(SOURCES[match["module"]])[match["name"]]
    return value[match["key"]] if match["key"] else value


class MapBuildingStandardTest(unittest.TestCase):
    def setUp(self):
        self.text = DOC.read_text()
        self.rows = rows(self.text)

    def test_every_number_matches_its_code(self):
        self.assertGreaterEqual(len(self.rows), 8)
        for rule, code, value in self.rows:
            self.assertEqual(resolve(code), float(value), msg=rule)

    def test_training_rows_match_the_training_hole(self):
        training = constants(TRAINING)
        marked = {CODE.match(code)["name"] for rule, code, _ in self.rows if "(Training)" in rule}
        self.assertEqual(marked, set(TRAINING_PAIRS))
        layout = constants(SOURCES["course_layout"])
        for standard, hole in TRAINING_PAIRS.items():
            self.assertEqual(layout[standard], training[hole], msg=standard)

    def test_the_draw_order_is_the_layout_order(self):
        order = constants(SOURCES["course_layout"])["DRAW_ORDER"]
        self.assertIn("drawn " + ", ".join(order), self.text.replace("\n   ", " "))

    def test_every_layout_surface_has_a_preset_and_spacing(self):
        build = constants(SOURCES["build_course"])
        for surface in constants(SOURCES["course_layout"])["DRAW_ORDER"]:
            self.assertIn(surface, build["PRESETS"])
            self.assertIn(surface, build["SPACING_M"])


if __name__ == "__main__":
    unittest.main()
