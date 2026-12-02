# SPDX-License-Identifier: MIT
"""Docs/CourseTurf.md's look specification must match the code it names, so the recipe cannot drift from the turf."""
import ast
import math
import re
import sys
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
DOC = PROJECT / 'Docs/CourseTurf.md'
sys.path.insert(0, str(HERE / 'blender'))
sys.path.insert(0, str(HERE.parents[1] / 'OpenGolfCourse/Scripts'))
import asset_naming  # noqa: E402
import training_turf  # noqa: E402
import turf_roughs  # noqa: E402
import turf_rules  # noqa: E402

# Modules a row may name. Modules that import unreal are read as text instead (FILE_SOURCE).
MODULES = {'training_turf': training_turf, 'turf_roughs': turf_roughs, 'turf_rules': turf_rules}
MODULE_SOURCE = re.compile(r"^(?P<module>\w+)(?P<path>(?:\.\w+|\[[^\]]+\])*)$")
FILE_SOURCE = re.compile(r"^(?P<file>\w+\.py) '(?P<key>\w+)'$")
STEP = re.compile(r"\.(\w+)|\[([^\]]+)\]")


def spec_rows(text):
    """(item, source, code value) for each row of the Look specification table."""
    section = text.split('## Look specification', 1)[1].split('\n## ', 1)[0]
    rows = [line for line in section.splitlines() if line.startswith('|')]
    cells = [[cell.strip() for cell in row.strip('|').split('|')] for row in rows[2:]]
    return [(item, source.strip('`'), value.strip('`')) for item, _, source, value in cells]


def resolve(source):
    """The value a row's source names, such as turf_roughs.ROUGHS['Primary'].lightness or turf_field.py 'Key'."""
    if match := FILE_SOURCE.match(source):
        text = (HERE / match['file']).read_text()
        found = re.search(rf"'{match['key']}'\s*[:,]\s*([-\d.]+)", text)
        if not found:
            raise LookupError(f'{source}: no literal for the key')
        return float(found[1])
    match = MODULE_SOURCE.match(source)
    if not match or match['module'] not in MODULES:
        raise LookupError(f'{source}: name one of {sorted(MODULES)}')
    value = MODULES[match['module']]
    for attribute, key in STEP.findall(match['path']):
        value = getattr(value, attribute) if attribute else value[ast.literal_eval(key)]
    return value


def same(a, b):
    if isinstance(a, dict) and isinstance(b, dict):
        return a.keys() == b.keys() and all(same(a[k], b[k]) for k in a)
    if isinstance(a, (tuple, list)) and isinstance(b, (tuple, list)):
        return len(a) == len(b) and all(same(x, y) for x, y in zip(a, b))
    if isinstance(a, (int, float)) and isinstance(b, (int, float)) and not isinstance(a, bool):
        return math.isclose(a, b, rel_tol=1e-9, abs_tol=1e-12)
    return a == b


class CourseTurfDocTest(unittest.TestCase):
    def setUp(self):
        self.text = DOC.read_text()

    def test_every_specified_value_matches_the_code(self):
        rows = spec_rows(self.text)
        self.assertGreaterEqual(len(rows), 25)
        for item, source, value in rows:
            with self.subTest(item=item):
                self.assertTrue(same(resolve(source), ast.literal_eval(value)), f'{source} is {resolve(source)!r}')

    def test_the_resolver_reads_both_kinds_of_source(self):
        self.assertEqual(resolve("turf_roughs.ROUGHS['Primary'].blade_mm"), (66, 100))
        self.assertEqual(resolve("training_turf.GATE_ON[2]"), .9)
        self.assertEqual(resolve("turf_field.py 'FairwayMowingPassWidthM'"), 3.2)
        with self.assertRaises(LookupError):
            resolve('turf_field.FIELD_PATH')

    def test_images_exist_and_wording_follows_the_rules(self):
        for image in re.findall(r'\]\((Images/[^)]+)\)', self.text):
            self.assertTrue((DOC.parent / image).is_file(), image)
        lowered = self.text.lower()
        for word in asset_naming.FORBIDDEN_WORDS:
            self.assertNotIn(word, lowered)


if __name__ == '__main__':
    unittest.main()
