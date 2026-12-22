# SPDX-License-Identifier: MIT
"""Apply local OpenStreetMap edits (osmChange files from iD) to an OSM XML extract.

    python apply_osm_changes.py <base.osm> <change.osc> [<change.osc> ...] <out.osm>

An author maps holes in iD and saves each session with "Download osmChange file" instead of uploading it
(Docs/CourseDesign/course_designer.md, Map holes in iD as local edits). prepare_course_site.py applies a recipe's
osm_edits folder this way, in file-name order, before it reads the map data.

Every iD export numbers its new elements -1, -2, ... from scratch, so two exports clash. The Nth change file after the
first has its new (negative) IDs, and its references to them, moved down by N * RENUMBER: the second file's way/-4
becomes way/-100004. Deleting an element an earlier file already deleted is not an error, since two holes' edits can
both remove the same old way.
"""
import sys
import xml.etree.ElementTree as ET

RENUMBER = 100000
ORDER = {"node": 1, "way": 2, "relation": 3}


def moved(value, offset):
    """An element ID or reference as numbered in the edited map: a new one is offset lower."""
    return str(int(value) - offset) if offset and int(value) < 0 else value


def apply_changes(base_path, change_paths):
    """The base extract with every change file applied in order, and the count of each (action, element) applied."""
    tree = ET.parse(base_path)
    root = tree.getroot()
    index = {(el.tag, el.get("id")): el for el in root if el.tag in ORDER}
    counts = {}
    for number, change in enumerate(change_paths):
        offset = number * RENUMBER
        for action in ET.parse(change).getroot():
            for el in action:
                el.set("id", moved(el.get("id"), offset))
                for nd in el.findall("nd"):
                    nd.set("ref", moved(nd.get("ref"), offset))
                for member in el.findall("member"):
                    member.set("ref", moved(member.get("ref"), offset))
                key = (el.tag, el.get("id"))
                counts[(action.tag, el.tag)] = counts.get((action.tag, el.tag), 0) + 1
                if action.tag == "delete":
                    old = index.pop(key, None)
                    if old is not None:
                        root.remove(old)
                elif action.tag in ("create", "modify"):
                    if action.tag == "create" and key in index:
                        raise ValueError(f"{change}: new {key[0]} {key[1]} already exists")
                    old = index.get(key)
                    if old is not None:
                        root.remove(old)
                    el.tail = "\n"
                    index[key] = el
                    root.append(el)
    # Nodes first, then ways, then relations, as OSM files order them; other children (bounds) stay first.
    children = sorted(list(root), key=lambda el: ORDER.get(el.tag, 0))
    for el in list(root):
        root.remove(el)
    root.extend(children)
    nodes = {el.get("id") for el in root if el.tag == "node"}
    missing = [(w.get("id"), nd.get("ref")) for w in root if w.tag == "way" for nd in w.findall("nd")
               if nd.get("ref") not in nodes]
    if missing:
        raise ValueError(f"Ways reference nodes the edits left out: {missing[:10]}")
    return tree, counts


def write(base_path, change_paths, out_path):
    tree, counts = apply_changes(base_path, change_paths)
    tree.write(out_path, encoding="utf-8", xml_declaration=True)
    return counts


if __name__ == "__main__":
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    *inputs, out = sys.argv[1:]
    applied = write(inputs[0], inputs[1:], out)
    print(sorted(applied.items()), "->", out)
