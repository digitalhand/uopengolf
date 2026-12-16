# SPDX-License-Identifier: MIT
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from apply_osm_changes import RENUMBER, apply_changes

BASE = """<?xml version="1.0" encoding="UTF-8"?>
<osm version="0.6">
  <bounds minlat="0" minlon="0" maxlat="1" maxlon="1"/>
  <node id="1" lat="0" lon="0"/><node id="2" lat="0" lon="1"/><node id="3" lat="1" lon="1"/>
  <way id="10"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/><tag k="golf" v="fairway"/></way>
  <way id="11"><nd ref="1"/><nd ref="3"/><tag k="golf" v="hole"/></way>
</osm>"""

# Hole 1: retags way 10, deletes way 11 and adds a green made of new nodes.
HOLE_1 = """<osmChange version="0.6">
  <create>
    <node id="-1" lat="0.5" lon="0.5"/><node id="-2" lat="0.5" lon="0.6"/><node id="-3" lat="0.6" lon="0.6"/>
    <way id="-1"><nd ref="-1"/><nd ref="-2"/><nd ref="-3"/><nd ref="-1"/><tag k="golf" v="green"/></way>
  </create>
  <modify><way id="10"><nd ref="1"/><nd ref="2"/><nd ref="3"/><nd ref="1"/><tag k="golf" v="rough"/></way></modify>
  <delete><way id="11"/></delete>
</osmChange>"""

# Hole 2, exported separately: iD numbers its new elements from -1 again, and it deletes way 11 too.
HOLE_2 = """<osmChange version="0.6">
  <create>
    <node id="-1" lat="0.2" lon="0.2"/><node id="-2" lat="0.2" lon="0.3"/><node id="-3" lat="0.3" lon="0.3"/>
    <way id="-1"><nd ref="-1"/><nd ref="-2"/><nd ref="-3"/><nd ref="-1"/><tag k="golf" v="bunker"/></way>
  </create>
  <delete><way id="11"/></delete>
</osmChange>"""


class ApplyChangesTests(unittest.TestCase):
    def apply(self, *changes):
        with TemporaryDirectory() as folder:
            base = Path(folder) / "base.osm"
            base.write_text(BASE, encoding="utf-8")
            paths = []
            for number, text in enumerate(changes, start=1):
                path = Path(folder) / f"hole_{number:02d}.osc"
                path.write_text(text, encoding="utf-8")
                paths.append(path)
            tree, counts = apply_changes(base, paths)
        root = tree.getroot()
        return {(el.tag, el.get("id")): el for el in root if el.tag in ("node", "way")}, counts, root

    def test_creates_modifies_and_deletes(self):
        elements, counts, _ = self.apply(HOLE_1)
        self.assertEqual(elements[("way", "-1")].find("tag").get("v"), "green")
        self.assertEqual(elements[("way", "10")].find("tag").get("v"), "rough")
        self.assertNotIn(("way", "11"), elements)
        self.assertEqual(counts[("create", "node")], 3)

    def test_later_files_have_their_new_ids_moved_apart(self):
        elements, _, _ = self.apply(HOLE_1, HOLE_2)
        moved = str(-1 - RENUMBER)
        self.assertEqual(elements[("way", "-1")].find("tag").get("v"), "green")
        bunker = elements[("way", moved)]
        self.assertEqual(bunker.find("tag").get("v"), "bunker")
        self.assertEqual([nd.get("ref") for nd in bunker.findall("nd")],
                         [str(-1 - RENUMBER), str(-2 - RENUMBER), str(-3 - RENUMBER), str(-1 - RENUMBER)])

    def test_two_files_may_delete_the_same_way(self):
        elements, _, _ = self.apply(HOLE_1, HOLE_2)
        self.assertNotIn(("way", "11"), elements)

    def test_nodes_come_before_ways(self):
        _, _, root = self.apply(HOLE_1)
        tags = [el.tag for el in root]
        self.assertEqual(tags[0], "bounds")
        self.assertLess(max(i for i, t in enumerate(tags) if t == "node"), min(i for i, t in enumerate(tags) if t == "way"))

    def test_a_way_whose_nodes_are_missing_is_refused(self):
        broken = HOLE_1.replace('<node id="-3" lat="0.6" lon="0.6"/>', "")
        with self.assertRaises(ValueError):
            self.apply(broken)


if __name__ == "__main__":
    unittest.main()
