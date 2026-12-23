# SPDX-License-Identifier: MIT
"""The numbers the course scripts share with the C++ have one definition each, in C++; course_constants.py copies them
and this test fails when a copy drifts or a script keeps its own."""
import re
from pathlib import Path
import unittest

try:
    import course_constants
except ImportError:
    course_constants = None

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
SHARED = ("TILE_M", "GRAVITY_CM_S2", "DROP_DRAG_PER_S")


def cpp_value(header, identifier):
    text = (PROJECT / header).read_text(encoding="utf-8")
    found = re.findall(rf"\b{re.escape(identifier)}\s*=\s*(-?[0-9.]+)\s*;", text)
    return [float(value) for value in found]


class SharedConstantTests(unittest.TestCase):
    def test_each_value_is_its_cpp_definition(self):
        self.assertIsNotNone(course_constants, "course_constants.py holds the values the scripts share with C++")
        for name in SHARED:
            header, identifier = course_constants.CPP_SOURCES[name]
            self.assertEqual(cpp_value(header, identifier), [float(getattr(course_constants, name))],
                             f"{name} is {identifier} in {header}")

    def test_the_editor_builds_ground_in_the_runtime_squares(self):
        tiles = (PROJECT / "Plugins/OpenGolfCourse/Source/OpenGolfCourseEditor/Public/OpenGolfTerrainTiles.h").read_text(encoding="utf-8")
        self.assertRegex(tiles, r"\bTileM\s*=\s*UOpenGolfTerrainDefinition::SquareM\s*;")

    def test_no_script_keeps_its_own_copy(self):
        copies = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                  for path in sorted((PROJECT / "Plugins").glob("*/Scripts/**/*.py"))
                  if path.name != "course_constants.py" and not path.name.startswith("test_")
                  for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                  if re.match(rf"\s*({'|'.join(SHARED)})\s*=\s*-?[0-9]", line)]
        self.assertEqual(copies, [])

    def test_no_cpp_divides_by_a_literal_square(self):
        literal = re.compile(r"/\s*64(\.0)?\b")
        found = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                 for root in ("Source", "Plugins/OpenGolfCourse/Source")
                 for path in sorted((PROJECT / root).rglob("*.cpp"))
                 for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                 if literal.search(line.split("//")[0])]
        self.assertEqual(found, [])

    def test_scatter_errors_give_the_cap_from_max_scatter_points(self):
        found = [f"{path.relative_to(PROJECT).as_posix()}:{number}"
                 for path in sorted((PROJECT / "Plugins/OpenGolfCourse/Source").rglob("*.cpp"))
                 for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1)
                 if "100,000" in line]
        self.assertEqual(found, [])


if __name__ == "__main__":
    unittest.main()
