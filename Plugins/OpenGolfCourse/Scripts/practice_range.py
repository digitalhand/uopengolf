# SPDX-License-Identifier: MIT
"""A practice range: part of the course it stands on, or a map of its own with the holes near it as scenery.

The map names the range's parts by their tags: tee=range_tee, fairway=range and green=range_green. A course whose map
has them says so in its site recipe, with the slopes its practice green and tee are levelled to:

    "practice_ground": {"green_slope": 0.0175, "tee_slope": 0.01}

course_layout.make_layout then draws the range among the holes (CourseRange): its tee and green belong to no hole, and
its roughs shape the range, not a hole near it.

For the game's Training map, prepare_course_site.py calls this make_layout instead when the recipe also has a
"practice_range" block, in course metres (x east, y north) of a recipe whose CRS is turned so the range runs along +x,
as Training expects:

    "practice_range": {"bounds_m": [west, south, east, north], "tee_m": [0, 0], "target_m": [240, 0],
                       "cup_near_m": [-16, -56]}

Every mapped surface wholly inside bounds_m is drawn, cut off by nothing; the others are left out. The result has no holes to play
("holes" is empty) and a "practice_range" record: the tee, the far end of the target line, the practice green's cup,
and own_regions, the surfaces that are the range's own rather than scenery, which carry the 3D grass.
"""
import math

import course_layout as course
from course_layout import GAP_M, MIN_AREA_M2, WATER_KINDS

PARTS = {"tee": ("tee", "range_tee"), "fairway": ("fairway", "range"), "green": ("green", "range_green")}
OWN_REACH_M = 3.0        # A surface this close to one of the range's parts is the range's own: its bunkers, rough, fringe.
GREEN_APRON_M = 2.5      # Levelled with the green: its fringe ring.
GREEN_BLEND_M = 6.0
TEE_APRON_M = 0.5
HORN_M = 10.0            # Bare ground mostly narrower than this, between two grass bands, reads as a torn edge.
HORN_SHARE = 0.75
HORN_REACH_M = 20.0      # Such bare ground is the range's, not a hole's, this close to one of its parts.
TEE_BLEND_M = 5.0


def _bounds(config):
    west, south, east, north = config["practice_range"]["bounds_m"]
    return [[west, south], [east, south], [east, north], [west, north]]


def _parts(collection):
    """The map feature of each of the range's parts."""
    found = {}
    for part, (key, value) in PARTS.items():
        features = [f for f in collection["features"] if f["properties"].get(key) == value
                    and f["geometry"]["type"] == "Polygon"]
        if len(features) != 1:
            raise ValueError(f"The map needs one area tagged {key}={value}, not {len(features)}")
        found[part] = features[0]
    return found


def levelled_ground(config, collection):
    """The range's surfaces whose survey ground is levelled (ground_levelling.py) before the layout reads it."""
    local, parts, block = course._local_transform(config), _parts(collection), config["practice_ground"]
    return [{"id": parts[part]["id"], "outline_m": local(parts[part]["geometry"]["coordinates"][0][:-1]),
             "slope": block[f"{part}_slope"], "apron_m": apron, "blend_m": blend}
            for part, apron, blend in (("tee", TEE_APRON_M, TEE_BLEND_M), ("green", GREEN_APRON_M, GREEN_BLEND_M))
            if block.get(f"{part}_slope")]


def _surfaces(collection, local, area):
    """(surfaces, lakes) wholly inside area, as course_layout reads them."""
    surfaces, lakes = [], []
    for feature in collection["features"]:
        kind = feature["properties"]["kind"]
        if feature["geometry"]["type"] != "Polygon" or kind == "course_boundary":
            continue
        outline = local(feature["geometry"]["coordinates"][0][:-1])
        if not area.Contains(course._polygon(outline)):
            continue
        if kind in WATER_KINDS:
            lakes.append({"id": feature["id"], "outline_m": outline})
        else:
            surfaces.append({"id": feature["id"], "surface": kind, "outline_m": outline,
                             "sets": course.tee_colours(feature["properties"].get("tee"))})
    return surfaces, lakes


def _scenery_holes(config, collection, local, area, surfaces, slope_at):
    """The records of the holes whose route lies inside area, and the tee boxes they may use."""
    features = collection["features"]
    numbers = config.get("source_holes", range(1, config["hole_count"] + 1))
    routes = {n: _route for n in numbers if len(_route := course._route_m(features, n, local)) >= 2
              and area.Contains(course._line(_route))}
    boxes = [s for s in surfaces if s["surface"] == "tee"
             and course._polygon(s["outline_m"]).GetArea() <= course.TEE_BOX_MAX_AREA_M2]
    greens = [s["outline_m"] for s in surfaces if s["surface"] == "green"]
    held = course.boxes_by_hole(boxes, {n: (route, course._yards(config, n)[1]) for n, route in routes.items()})
    return [course._hole(config, n, features, route, greens, slope_at, None, held.get(n, []))
            for n, route in routes.items()], boxes


def _inner_roughs(roughs, regions, fairway_id):
    """Mapped roughs inside the range's fairway, such as the one round its tee, settled round what stands in them.

    shape_with_rough leaves a rough under another surface out; on a fairway it is grass cut longer, drawn over it."""
    inner = []
    shapes = [(r["surface"], course._polygon(r["outline_m"])) for r in regions]
    fairways = [s for r, (_, s) in zip(regions, shapes) if r["id"].split("#")[0] == fairway_id]
    for rough in roughs:
        shape = course._rounded(course._polygon(rough["outline_m"]), course.ROUGH_ROUNDING_M)
        fairway = next((s for s in fairways if s.Contains(shape)), None)
        if fairway is None:
            continue
        shape = course._settle_rough(shape, [(kind, s) for kind, s in shapes if s is not fairway])
        shape = shape.Intersection(fairway.Buffer(-GAP_M, 8))
        inner += [{"id": rough["id"], "surface": "rough", "outline_m": course._outline(p.SimplifyPreserveTopology(0.02))}
                  for p in course._parts(shape) if p.GetArea() >= MIN_AREA_M2]
    return inner


def without_horns(ground, parts):
    """ground without the bare patches beside parts of which less than HORN_SHARE is HORN_M wide. The green's rough has
    desert right outside it, and the range and the next hole's tees keep their grass bands clear of it: so close
    together, they leave it only horns, which the bands cover better."""
    def broad(region):
        shape = course._polygon(region["outline_m"])
        opened = shape.Buffer(-HORN_M / 2, 8).Buffer(HORN_M / 2, 8)
        return opened.GetArea() >= HORN_SHARE * shape.GetArea()
    return [r for r in ground if r["surface"] != "bare" or broad(r)
            or course._polygon(r["outline_m"]).Distance(parts) > HORN_REACH_M]


def draw(regions, roughs, holes, lines, outlines, fairway_id, water):
    """(regions, ground, outside): the cleaned regions in drawing order with the ground the mapped roughs make.

    The range and its green take part as two holes, lines, so the green's rough shapes the green and not a hole near
    it. outlines are the range's parts. ground and outside are as course_layout.shape_with_rough gives them."""
    inner = _inner_roughs(roughs, regions, fairway_id)
    ground, outside = course.shape_with_rough(regions, [r for r in roughs if r["id"] not in {i["id"] for i in inner}],
                                              holes + lines, water)
    ground = without_horns(ground, course._union([course._polygon(o) for o in outlines]))
    after_fairways = sum(r["surface"] == "fairway" for r in regions)  # clean_regions draws the fairways first.
    return ground + regions[:after_fairways] + inner + regions[after_fairways:], ground, outside


def _lines(tee, target, near, green):
    """The range's and its green's lines of play: down the target line, and over the green's middle from near."""
    middle = course._polygon(green).Centroid()
    return [{"number": "range", "routing_m": [tee, target]},
            {"number": "green", "routing_m": [near, [2 * middle.GetX() - near[0], 2 * middle.GetY() - near[1]]]}]


class CourseRange:
    """The practice range among a course's holes (a recipe's "practice_ground" block), for course_layout.make_layout."""

    def __init__(self, collection, local):
        parts = _parts(collection)
        self.ids = {feature["id"] for feature in parts.values()}
        self.fairway_id = parts["fairway"]["id"]
        outline = {part: local(feature["geometry"]["coordinates"][0][:-1]) for part, feature in parts.items()}
        self.outlines = list(outline.values())
        middle = course._polygon(outline["tee"]).Centroid()
        tee = [middle.GetX(), middle.GetY()]
        centre = course._polygon(outline["green"]).Centroid()
        self.lines = _lines(tee, max(outline["fairway"], key=lambda p: math.dist(p, tee)),
                            max(outline["green"], key=lambda p: math.dist(p, (centre.GetX(), centre.GetY()))), outline["green"])

    def draw(self, regions, roughs, holes, water):
        return draw(regions, roughs, holes, self.lines, self.outlines, self.fairway_id, water)


def make_layout(config, collection, slope_at=None):
    """The practice range's layout, in the form course_layout.make_layout gives a course's."""
    slope_at = slope_at or (lambda _x, _y: 0.0)
    block = config["practice_range"]
    local, bounds = course._local_transform(config), _bounds(config)
    area = course._polygon(bounds)
    part_ids = {part: feature["id"] for part, feature in _parts(collection).items()}
    surfaces, lakes = _surfaces(collection, local, area)
    if missing := sorted(set(part_ids.values()) - {s["id"] for s in surfaces}):
        raise ValueError(f"The practice range's bounds_m must hold all of {', '.join(missing)}")
    holes, boxes = _scenery_holes(config, collection, local, area,
                                  [s for s in surfaces if s["id"] not in part_ids.values()], slope_at)
    regions = course.clean_regions(surfaces + course._pads(holes, None, boxes))
    roughs = [s for s in surfaces if s["surface"] == "rough"]
    outlines = {s["id"]: s["outline_m"] for s in surfaces}
    near = block["cup_near_m"]
    water = [{"id": w["id"], "outline_m": course._outline(course._polygon(course._smoothed(w["outline_m"], 1.0)))} for w in lakes]
    regions, _, _ = draw(regions, roughs, holes, _lines(block["tee_m"], block["target_m"], near, outlines[part_ids["green"]]),
                         [outlines[i] for i in part_ids.values()], part_ids["fairway"], [w["outline_m"] for w in water])
    course._check_separate(regions)
    own = course._union([course._polygon(s["outline_m"]) for s in surfaces if s["id"] in part_ids.values()]).Buffer(OWN_REACH_M, 8)
    shapes = {r["id"]: course._polygon(r["outline_m"]) for r in regions}
    cleaned_green = next(r["outline_m"] for r in regions if r["id"] == part_ids["green"])
    cup, note = course.choose_cup(cleaned_green, near, slope_at)
    return {"version": 2, "name": config["name"], "crs": config["crs"], "origin_m": config["origin_m"],
            "attribution": collection["attribution"], "license": collection["license"], "boundary_m": bounds,
            "holes": [], "regions": regions, "water": water, "play_area_m": course.play_area(bounds, regions),
            "practice_range": {
                "tee_m": block["tee_m"], "target_m": block["target_m"],
                "cup_m": [round(v, 3) for v in cup], "review": [note] if note else [],
                "length_m": round(math.dist(block["tee_m"], block["target_m"]), 2),
                "parts": part_ids, "scenery_holes": [h["number"] for h in holes],
                "own_regions": [r["id"] for r in regions if r["surface"] not in ("bare", "native")
                                and own.Intersection(shapes[r["id"]]).GetArea() >= 0.5 * shapes[r["id"]].GetArea()]}}
