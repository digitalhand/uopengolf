# SPDX-License-Identifier: MIT
"""Convert mapped golf features to an editable layout in local metres.

Outlines from public maps overlap and cross freely, but the terrain builder needs outlines that are
either apart or nested, so every surface edge becomes one clean constrained edge. clean_regions settles
each crossing the way a course is mown: a fairway grows a collar around a tee that crosses it, stops short
of every green's fringe ring and steps back from a bunker; a bunker or tee gives way to a green, and a fringe
narrows beside a bunker or tee. Cups are chosen on flat ground away
from the green edge. Every published tee set stands in the mapped tee box its tee=* tag names or that fits its
yardage, or else gets a tee pad along the route, clear of the lakes. A tee the author moved in
the corrections file gets its pad where the author placed it, while the layout keeps the map estimate.
Every green gets a fringe ring and the fairway stops short of it, as on Training (FRINGE_WIDTH_M and the constants
beside it; Docs/CourseDesign/map_building_standard.md).
A mapped rough (golf=rough) is its hole's grass: bare native ground lies right outside it (shape_with_rough), where
other holes keep the rough band the ground draws round their play.
"""
import math

from osgeo import ogr, osr

import course_bounds
import course_corrections
from outline_smoothing import smooth_outline

ogr.UseExceptions()

DRAW_ORDER = ("fairway", "tee", "fringe", "green", "bunker")  # Later surfaces win where outlines nest.
WATER_KINDS = ("water_hazard", "lateral_water_hazard", "water")
YARD_M = 0.9144
GAP_M = 0.5          # Clearance between two surface edges after cleanup.
PEER_GAP_M = 1.1     # A bunker or tee stays this far from a green, so a fairway edge fits between them.
MIN_AREA_M2 = 2.0
CUP_EDGE_M = 4.0
CUP_FALLBACK_EDGE_M = 2.0
CUP_MAX_SLOPE = 0.03
TEE_PAD_WIDTH_M = 5.0
TEE_PAD_LENGTH_M = 10.0
TEE_LEVEL_SLOPE = 0.04
TEE_SEARCH_M = 25
TEE_WATER_SEARCH_M = 60  # A tee placed in a lake looks this far for the shore.
TEE_WATER_CLEARANCE_M = TEE_PAD_LENGTH_M / 2 + 2.0  # A placed tee keeps its whole pad, and 2 m more, off every lake.
# A mapped tee box (golf=tee) holds a hole's tee sets when it lies this close to the part of the route the tees use,
TEE_BOX_REACH_M = 30.0
# or this close when its tee=* tag names one of them: forward tees often stand well off the back tee's line.
TEE_BOX_NAMED_REACH_M = 60.0
# and holds one set when a point inside it is within this of the set's yardage from the green.
TEE_BOX_FIT_M = 20.0
TEE_BOX_INSET_M = 1.0  # A tee is placed this far inside its box, so the cleaned box still holds it.
# A mapped tee area larger than this is not one tee box: Campestre's hole 5 fairway was tagged golf=tee (15,000 m2).
TEE_BOX_MAX_AREA_M2 = 2000.0
ESTIMATE_MAPPED_SHARE = 0.3  # An author estimate this much covered by a mapped surface of its kind is left out.
PLAY_AREA_MARGIN_M = 25.0    # Rough this far outside the course boundary is built as finely as the rough inside it.
PLAY_AREA_CLEARANCE_M = 3.0  # The play area's edge keeps this far from every surface edge.
# The map-building standard (Docs/CourseDesign/map_building_standard.md) surrounds every green as Training does
# (savanna_hole.py): a fringe ring, a fairway that stops short of it, and bunkers kept clear of it.
FRINGE_WIDTH_M = 2.0         # Training's ring measures 1.9-2.0 m.
FAIRWAY_FRINGE_GAP_M = 1.0   # savanna_hole.FAIRWAY_GAP_M: the strip between shows as first cut and plays as rough.
FRINGE_CLEARANCE_M = 1.5     # savanna_hole.MIN_BUNKER_CLEARANCE_M, from mapped bunkers and tees.
FRINGE_MIN_WIDTH_M = 0.5     # Where a mapped bunker or tee is closer, the ring narrows to this; the map is not moved.
FRINGE_ROUNDING_M = 0.5      # Rounds the corners the clearances cut into the ring.
# A mapped rough (golf=rough) is its hole's grass, with the desert right outside it. The savanna ground's rough band
# reaches 16 m from play (savanna_layout.ROUGH_SOLID_M + ROUGH_FADE_M); bare native ground covers that, and one rough
# mask texel more, round the play a mapped rough shapes.
NATIVE_REACH_M = 20.0
BAND_REACH_M = 16.0          # Play no mapped rough shapes keeps its rough band and its fade this far from bare ground.
ROUGH_HOLD_SHARE = 0.5       # A rough shapes the holes whose green or fairway it holds this share of.
ROUGH_GAP_M = GAP_M / 2      # A rough edge keeps this far from surface edges: half the gap, so it fits between two.
ROUGH_GROUND = ("rough", "bare", "native")  # The surfaces shape_with_rough makes.
BUNKER_REACH_M = 3.0         # A bunker of a hole the rough shapes this near its edge joins it: grass meets the sand.
BUNKER_SEAM_M = 0.05         # Such a bunker stands this far out of the rough: the desert meets its sand behind.
BUNKER_SEAM_EDGE_M = 0.01    # The desert's edge runs through that seam this far off the sand, so the desert holds the sand.
BUNKER_TAPER_STEPS = 10      # Steps in which the desert's edge closes from the rough's band to the seam, over GAP_M.
BUNKER_BACK_M = 0.5          # Mapped grass thinner than this between such a bunker's sand and the desert is left out.
BUNKER_BAY_M = 1.5           # A bay of its sand narrower than twice this, opening onto the grass, is grass.
# Once a course maps its rough, a hole without a mapped rough is flagged: its edge is the blended band, which looks soft.
NO_ROUGH_NOTE = "no mapped rough outline (golf=rough) round its play: its rough is the blended band"
ROUGH_ROUNDING_M = 1.5       # A mapped rough's hooks and notches narrower than twice this are rounded off.


def join_route(parts):
    """Join directed sections at common nodes. Ambiguous branches need a designer."""
    if not parts:
        return []
    starts = [p for p in parts if not any(other[-1] == p[0] for other in parts)]
    if len(starts) != 1:
        return []
    route = list(starts[0])
    remaining = [part for part in parts if part is not starts[0]]
    while remaining:
        next_parts = [part for part in remaining if part[0] == route[-1]]
        if len(next_parts) != 1:
            return []
        route.extend(next_parts[0][1:])
        remaining.remove(next_parts[0])
    return route


def route_length_m(route):
    return sum(math.dist(a, b) for a, b in zip(route, route[1:]))


def along(route, distance):
    """The point distance metres along route, clamped to its ends."""
    for start, end in zip(route, route[1:]):
        length = math.dist(start, end)
        if distance <= length and length:
            return [a + (b - a) * distance / length for a, b in zip(start, end)]
        distance -= length
    return list(route[-1])


def rings_from_ways(ways):
    """Closed rings from the outer member ways of a multipolygon, joined end to end in either direction."""
    pending = [list(map(list, w)) for w in ways if len(w) >= 2]
    rings = []
    while pending:
        ring = pending.pop(0)
        while ring[0] != ring[-1]:
            match = next((w for w in pending if w[0] == ring[-1] or w[-1] == ring[-1]), None)
            if match is None:
                break
            pending.remove(match)
            ring.extend((match if match[0] == ring[-1] else match[::-1])[1:])
        if ring[0] == ring[-1] and len(ring) >= 4:
            rings.append(ring[:-1])
    return rings


# Geometry helpers over OGR (GEOS). Outlines are lists of [x, y] without a repeated closing point.

def _polygon(points):
    ring = ogr.Geometry(ogr.wkbLinearRing)
    for x, y in [*points, points[0]]:
        ring.AddPoint_2D(float(x), float(y))
    shape = ogr.Geometry(ogr.wkbPolygon)
    shape.AddGeometry(ring)
    return shape.MakeValid() if not shape.IsValid() else shape


def _parts(shape):
    """Polygons inside shape, without their holes; the terrain fills a hole with whatever nests inside it."""
    if shape is None or shape.IsEmpty():
        return []
    kind = ogr.GT_Flatten(shape.GetGeometryType())
    if kind == ogr.wkbPolygon:
        outer = ogr.Geometry(ogr.wkbPolygon)
        outer.AddGeometry(shape.GetGeometryRef(0).Clone())
        return [outer]
    if kind in (ogr.wkbMultiPolygon, ogr.wkbGeometryCollection):
        return [p for i in range(shape.GetGeometryCount()) for p in _parts(shape.GetGeometryRef(i))]
    return []


def _outline(shape):
    ring = shape.GetGeometryRef(0)
    points = [[round(ring.GetX(i), 3), round(ring.GetY(i), 3)] for i in range(ring.GetPointCount() - 1)]
    return [p for i, p in enumerate(points) if p != points[i - 1]]


def _distinct(points, minimum=0.05):
    kept = []
    for p in points:
        if not kept or math.dist(p, kept[-1]) >= minimum:
            kept.append(p)
    while len(kept) > 1 and math.dist(kept[0], kept[-1]) < minimum:
        kept.pop()
    return kept


def _smoothed(points, spacing):
    points = _distinct(points)
    if spacing is None or len(points) < 3:
        return points
    return smooth_outline(points, spacing)


def _conflict(a, b):
    return a.Boundary().Intersects(b.Boundary()) or a.Boundary().Distance(b.Boundary()) < GAP_M * 0.2


def _union(shapes):
    result = None
    for shape in shapes:
        result = shape.Clone() if result is None else result.Union(shape)
    return result


def _merge_surface(items):
    """Overlapping or touching outlines of one surface become one; the first ID of each group is kept."""
    groups = []
    for rid, shape in items:
        touching = [g for g in groups if g[1].Intersects(shape)]
        ids = [i for g in touching for i in g[0]] + [rid]
        merged = _union([g[1] for g in touching] + [shape])
        groups = [g for g in groups if g not in touching] + [(ids, merged)]
    return [(ids, part) for ids, shape in groups for part in _parts(shape)]


def _give_way(shape, others, gap, reach=0.0):
    """shape without the parts of others it conflicts with or comes within reach of, kept gap away from them."""
    near = [o for o in others if _conflict(shape, o) or shape.Distance(o) < reach]
    return shape.Difference(_union([o.Buffer(gap, 4) for o in near])) if near else shape


def _grow_around(shape, others, gap, rounds=6):
    """shape grown to hold the others it conflicts with; growing can reach the next one, so repeat."""
    for _ in range(rounds):
        near = [o for o in others if _conflict(shape, o)]
        if not near:
            break
        shape = shape.Union(_union([o.Buffer(gap, 4) for o in near]))
    return shape


def _keep_away(shape, others, gap):
    """shape without whatever lies within gap of the others."""
    near = [o for o in others if shape.Distance(o) < gap]
    return shape.Difference(_union([o.Buffer(gap, 8) for o in near])) if near else shape


def _fringe(green, keep_clear):
    """The fringe around one green: FRINGE_WIDTH_M wide, narrowed to stay FRINGE_CLEARANCE_M from the mapped bunkers
    and tees in keep_clear, but never narrower than FRINGE_MIN_WIDTH_M. The region holds the green, which nests in it."""
    narrowest = green.Buffer(FRINGE_MIN_WIDTH_M, 8)
    ring = _keep_away(green.Buffer(FRINGE_WIDTH_M, 8), keep_clear, FRINGE_CLEARANCE_M).Union(narrowest)
    ring = ring.Buffer(-FRINGE_ROUNDING_M, 8).Buffer(FRINGE_ROUNDING_M, 8).Union(narrowest)
    return next(p for p in _parts(ring) if p.Contains(green))


def _settle(by_surface):
    greens = [s for _, s in by_surface["green"]]
    # A bunker or tee nearer a green than its narrowest fringe gives way to it as if they crossed.
    reach = FRINGE_MIN_WIDTH_M + GAP_M * 0.2
    by_surface["bunker"] = [(i, b) for i, s in by_surface["bunker"]
                            for b in _parts(_give_way(s, greens, PEER_GAP_M, reach))]
    bunkers = [s for _, s in by_surface["bunker"]]
    by_surface["tee"] = [(i, t) for i, s in by_surface["tee"]
                         for t in _parts(_give_way(_give_way(s, greens, PEER_GAP_M, reach), bunkers, PEER_GAP_M))]
    tees = [s for _, s in by_surface["tee"]]
    by_surface["fringe"] = _merge_surface([(f"fringe/{ids[0]}", _fringe(s, bunkers + tees)) for ids, s in by_surface["green"]])
    fringes = [s for _, s in by_surface["fringe"]]
    fairways = [(i, _keep_away(_give_way(_grow_around(s, tees, GAP_M), bunkers, GAP_M), fringes, FAIRWAY_FRINGE_GAP_M))
                for i, s in by_surface["fairway"]]
    by_surface["fairway"] = _merge_surface([(i, p) for ids, s in fairways for i in ids[:1] for p in _parts(s)])
    return by_surface


def _named(by_surface):
    result = []
    for surface in DRAW_ORDER:
        used = {}
        for ids, shape in sorted(by_surface[surface], key=lambda item: item[0]):
            if shape.GetArea() < MIN_AREA_M2:
                continue
            rid = ids[0]
            used[rid] = used.get(rid, 0) + 1
            result.append({"id": rid if used[rid] == 1 else f"{rid}#{used[rid]}", "surface": surface,
                           "outline_m": _outline(shape.SimplifyPreserveTopology(0.02))})
    return result


def _meet(a, b):
    """Two outlines that overlap or share an edge; touching at a point is not meeting."""
    overlap = a.Intersection(b)
    if overlap.GetDimension() == 2 and overlap.GetArea() > 1e-4:
        return True
    shared = a.Boundary().Intersection(b.Boundary())
    return shared.GetDimension() >= 1 and shared.Length() > 1e-3


def _check_separate(regions):
    shapes = [_polygon(r["outline_m"]) for r in regions]
    # clean_regions merges the outlines of one surface; shape_with_rough's ground is checked within its surfaces too.
    crossing = [(a["id"], b["id"]) for i, a in enumerate(regions) for j, b in enumerate(regions[i + 1:], i + 1)
                if (shapes[i].Boundary().Intersects(shapes[j].Boundary()) if a["surface"] != b["surface"] else
                    a["surface"] in ROUGH_GROUND and _meet(shapes[i], shapes[j]))]
    if crossing:
        raise ValueError(f"Outlines still cross after cleanup; correct them by hand: {crossing[:8]}")


def clean_regions(regions, smooth_m=1.0):
    """Regions in drawing order whose outlines never cross or touch, each keeping a source ID."""
    by_surface = {surface: [] for surface in DRAW_ORDER}
    for region in regions:
        if region["surface"] in by_surface:
            points = region["outline_m"] if region["surface"] == "tee" else _smoothed(region["outline_m"], smooth_m)
            by_surface[region["surface"]].extend((region["id"], p) for p in _parts(_polygon(points)))
    by_surface = {s: _merge_surface(items) for s, items in by_surface.items()}
    cleaned = _named(_settle(by_surface))
    _check_separate(cleaned)
    return cleaned


def _point(x, y):
    p = ogr.Geometry(ogr.wkbPoint)
    p.AddPoint_2D(float(x), float(y))
    return p


def choose_cup(green_outline, target, slope_at, step=1.0):
    """A cup position on flat green away from its edge, nearest target; a note says why one needs review."""
    if not green_outline:
        return list(target), "no mapped green at the end of the route"
    green = _polygon(green_outline)
    edge = green.Boundary()
    x0, x1, y0, y1 = green.GetEnvelope()
    candidates = []
    for i in range(int((x1 - x0) / step) + 1):
        for j in range(int((y1 - y0) / step) + 1):
            x, y = x0 + i * step, y0 + j * step
            p = _point(x, y)
            if green.Contains(p):
                candidates.append((math.dist((x, y), target), edge.Distance(p), slope_at(x, y), [float(x), float(y)]))
    candidates.sort(key=lambda c: c[0])
    for distance, clearance, slope, point in candidates:
        if clearance >= CUP_EDGE_M and slope < CUP_MAX_SLOPE:
            return point, None
    usable = [c for c in candidates if c[1] >= CUP_FALLBACK_EDGE_M] or candidates
    if not usable:
        return list(target), "green too small for a cup"
    best = min(usable, key=lambda c: (round(c[2], 3), c[0]))
    return best[3], f"cup slope {best[2] * 100:.1f} % with {best[1]:.1f} m to the edge"


def place_tees(route, published_yards):
    """The longest set at the route start; shorter sets move forward along the route by their yardage."""
    back = max(published_yards.values())
    return {name: [round(v, 3) for v in along(route, (back - yards) * YARD_M)] for name, yards in published_yards.items()}


def _remaining_m(route, point):
    """Route length still to play from where point sits along the route."""
    total, walked, best = route_length_m(route), 0.0, None
    for a, b in zip(route, route[1:]):
        length = math.dist(a, b)
        t = 0.0 if not length else max(0.0, min(1.0, ((point[0] - a[0]) * (b[0] - a[0]) + (point[1] - a[1]) * (b[1] - a[1])) / length ** 2))
        foot = (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)
        candidate = (math.dist(point, foot), total - walked - t * length)
        best = candidate if best is None or candidate[0] < best[0] else best
        walked += length
    return best[1]


def _level(slope_at, x, y):
    return all(slope_at(x + dx, y + dy) < TEE_LEVEL_SLOPE for dx, dy in ((0, 0), (1, 0), (-1, 0), (0, 1), (0, -1)))


def _head(route, length):
    """The first length metres of route."""
    head, walked = [list(route[0])], 0.0
    for a, b in zip(route, route[1:]):
        step = math.dist(a, b)
        if walked + step >= length:
            head.append(along([a, b], length - walked))
            return head
        head.append(list(b))
        walked += step
    return head


def tee_section(route, published_yards):
    """The part of the route the tee sets stand along: from the back tee to past the shortest set's tee."""
    return _head(route, (max(published_yards.values()) - min(published_yards.values())) * YARD_M + TEE_BOX_FIT_M)


def tee_colours(value):
    """The tee sets a mapped box's tee=* tag names, lower case: "Red;White" names red and white."""
    return sorted({part.strip().lower() for part in (value or "").split(";") if part.strip()})


def _reach(box, published_yards):
    """How far from a hole's tee section a mapped tee box may stand and still hold the hole's tees."""
    named = any(name.lower() in box.get("sets", ()) for name in published_yards)
    return TEE_BOX_NAMED_REACH_M if named else TEE_BOX_REACH_M


def box_tees(route, published_yards, tees, boxes, wet_at=None):
    """The tee sets the mapped tee boxes hold, each at the point inside a box that best keeps its yardage, and notes.

    boxes are {"outline_m", "sets"}: an outline in local metres and the tee sets its tee=* tag names (tee_colours).
    tees are the sets placed along the route (place_tees), kept where they already stand in a box. A point counts when
    it is within TEE_BOX_REACH_M (TEE_BOX_NAMED_REACH_M in a box that names one of the hole's sets) of the tee section
    of the route and wet_at(x, y) is false. A set a box names stands in
    a box that names it, however far that is from its yardage (a note says when it is more than TEE_BOX_FIT_M). Any
    other set takes the best point in any box within TEE_BOX_FIT_M of its yardage; a set no box fits is left out.
    """
    wet_at = wet_at or (lambda _x, _y: False)
    back, total = max(published_yards.values()), route_length_m(route)
    section = _line(tee_section(route, published_yards))
    candidates = []
    for box in boxes:
        shape = _polygon(box["outline_m"])
        reach = _reach(box, published_yards)
        if shape.Distance(section) > reach:
            continue
        inner = shape.Buffer(-TEE_BOX_INSET_M, 4)
        inner = shape if inner.IsEmpty() else inner
        x0, x1, y0, y1 = inner.GetEnvelope()
        inside = inner.PointOnSurface()
        points = [(inside.GetX(), inside.GetY())] + [tuple(p) for p in tees.values() if inner.Contains(_point(*p))]
        points += [(x0 + 0.5 + i, y0 + 0.5 + j) for i in range(math.ceil(x1 - x0)) for j in range(math.ceil(y1 - y0))]
        for x, y in points:
            p = _point(x, y)
            if inner.Contains(p) and not wet_at(x, y) and (off := p.Distance(section)) <= reach:
                candidates.append((x, y, _remaining_m(route, (x, y)), off, set(box.get("sets", ()))))
    result, notes = {}, []
    for name, yards in published_yards.items():
        target = total - (back - yards) * YARD_M
        named = [c for c in candidates if name.lower() in c[4]]
        best = min(named or candidates, key=lambda c: abs(c[2] - target) + 0.25 * c[3], default=None)
        if best and (named or abs(best[2] - target) <= TEE_BOX_FIT_M):
            result[name] = [round(best[0], 3), round(best[1], 3)]
            if abs(best[2] - target) > TEE_BOX_FIT_M:
                notes.append(f"the {name} tee box stands {abs(best[2] - target) / YARD_M:.0f} yd from its yardage")
    return result, notes


def level_tees(route, published_yards, tees, slope_at, wet_at=None):
    """Each tee moved onto the nearest level, dry ground that keeps its yardage; notes name tees left on a slope or in
    water. wet_at(x, y) is true where a tee's pad would reach a lake; a forward tee placed along the route can land in
    one the hole crosses."""
    wet_at = wet_at or (lambda _x, _y: False)
    back, total = max(published_yards.values()), route_length_m(route)
    result, notes = {}, []
    for name, start in tees.items():
        in_water = wet_at(*start)
        if not in_water and _level(slope_at, *start):
            result[name] = list(start)
            continue
        target = total - (back - published_yards[name]) * YARD_M
        reach = TEE_WATER_SEARCH_M if in_water else TEE_SEARCH_M
        best = None
        for i in range(-reach, reach + 1):
            for j in range(-reach, reach + 1):
                x, y = start[0] + i, start[1] + j
                offset = math.hypot(i, j)
                if offset > reach or (best and offset * 0.5 >= best[0]) or wet_at(x, y) or not _level(slope_at, x, y):
                    continue
                score = abs(_remaining_m(route, (x, y)) - target) + 0.5 * offset
                if best is None or score < best[0]:
                    best = (score, [round(x, 3), round(y, 3)])
        if best is None:
            ground = "dry, level" if in_water else "level"
            notes.append(f"{name} tee has no {ground} ground within {reach} m")
        result[name] = best[1] if best else list(start)
    return result, notes


def _heading(route, point):
    """Direction of play at the route section nearest point."""
    best = min(zip(route, route[1:]), key=lambda s: _point(*point).Distance(_line(s)))
    dx, dy = best[1][0] - best[0][0], best[1][1] - best[0][1]
    length = math.hypot(dx, dy) or 1.0
    return dx / length, dy / length


def _line(points):
    line = ogr.Geometry(ogr.wkbLineString)
    for x, y in points:
        line.AddPoint_2D(float(x), float(y))
    return line


def _pad(point, heading):
    ux, uy = heading
    vx, vy = -uy, ux
    half_l, half_w = TEE_PAD_LENGTH_M / 2 - 1, TEE_PAD_WIDTH_M / 2 - 1
    corners = [[point[0] + ux * a * half_l + vx * b * half_w, point[1] + uy * a * half_l + vy * b * half_w]
               for a, b in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return _polygon(corners).Buffer(1.0, 4)  # Rounded corners.


def tee_pads(number, route, tees):
    """Rounded tee pads, one per tee set, merged where they overlap."""
    shapes = [(f"tee/{number}/{name}", _pad(point, _heading(route, point))) for name, point in tees.items()]
    return [{"id": ids[0], "surface": "tee", "outline_m": _outline(shape)} for ids, shape in _merge_surface(shapes)]


def _containing(outlines, point, reach=30.0):
    p = _point(*point)
    shapes = [(o, _polygon(o)) for o in outlines]
    inside = [o for o, s in shapes if s.Contains(p)]
    if inside:
        return inside[0]
    near = sorted(((s.Distance(p), o) for o, s in shapes), key=lambda item: item[0])
    return near[0][1] if near and near[0][0] <= reach else None


def play_area(boundary, regions):
    """The course boundary grown by PLAY_AREA_MARGIN_M and around every surface that reaches past it.

    The terrain builds rough inside it more finely than the rough farther out. Every surface outline is either
    inside it or apart from it, never crossing it, so its edge is one more clean constrained edge.
    """
    shape = _polygon(boundary).Buffer(PLAY_AREA_MARGIN_M, 4)
    for region in regions:
        shape = shape.Union(_polygon(region["outline_m"]).Buffer(PLAY_AREA_CLEARANCE_M, 4))
    largest = max(_parts(shape), key=lambda part: part.GetArea())
    return _outline(largest.SimplifyPreserveTopology(0.5))


def _local_transform(config):
    source = osr.SpatialReference()
    source.ImportFromEPSG(4326)
    source.SetAxisMappingStrategy(osr.OAMS_TRADITIONAL_GIS_ORDER)
    target = osr.SpatialReference()
    target.SetFromUserInput(config["crs"])
    target.SetAxisMappingStrategy(osr.OAMS_TRADITIONAL_GIS_ORDER)
    transform = osr.CoordinateTransformation(source, target)
    east, north, _ = config["origin_m"]

    def local(coords):
        return [[round(x - east, 3), round(y - north, 3)] for x, y, _ in transform.TransformPoints(coords)]
    return local


def _segments(features, number):
    return [f for f in features if f["properties"]["kind"] == "hole" and f["properties"].get("ref") == str(number)]


def _route_m(features, number, local):
    route = join_route([f["geometry"]["coordinates"] for f in _segments(features, number)])
    return local(route) if route else []


def _yards(config, number):
    slot = config.get("source_holes", list(range(1, config["hole_count"] + 1))).index(number)
    return slot, {k: v[slot] for k, v in config["tee_yards"].items()}


def boxes_by_hole(boxes, routes):
    """Each mapped tee box ({"outline_m", "sets"}) given to the one hole whose tee section of the route lies nearest
    it, within its reach for that hole (_reach); routes maps hole numbers to (route, published yards)."""
    sections = {number: (_line(tee_section(route, yards)), yards) for number, (route, yards) in routes.items()
                if len(route) >= 2}
    result = {}
    for box in boxes:
        shape = _polygon(box["outline_m"])
        near = min(((shape.Distance(line), number) for number, (line, yards) in sections.items()
                    if shape.Distance(line) <= _reach(box, yards)), default=None)
        if near:
            result.setdefault(near[1], []).append(box)
    return result


def _hole(config, number, features, route_m, greens, slope_at, wet_at=None, boxes=(), in_lake=None):
    slot, yards = _yards(config, number)
    record = {"number": number, "par": config["par"][slot], "published_yards": yards,
              "ways": [f["id"] for f in _segments(features, number)], "routing_m": route_m, "review": []}
    if len(route_m) < 2:
        record["review"].append("no connected route in the map data")
        return record
    record["mapped_length_yards"] = round(route_length_m(route_m) / YARD_M, 1)
    green = _containing(greens, route_m[-1])
    record["cup_m"], note = choose_cup(green, route_m[-1], slope_at)
    if note:
        record["review"].append(note)
    placed = place_tees(route_m, yards)
    # A mapped tee box is level, dry ground on the course even where the survey says otherwise.
    boxed, box_notes = box_tees(route_m, yards, placed, boxes, in_lake)
    levelled, notes = level_tees(route_m, yards, {n: p for n, p in placed.items() if n not in boxed}, slope_at, wet_at)
    notes = box_notes + notes
    record["tees_m"] = {name: boxed[name] if name in boxed else levelled[name] for name in yards}
    if boxes and (unfit := [f"{name} ({yards[name]} yd)" for name in yards if name not in boxed]):
        notes.append(f"no mapped tee box fits {', '.join(unfit)}")
    record["review"].extend(notes)
    return record


def _pads(holes, corrections, boxes=()):
    """Tee pads at each tee as the author corrected it, so a moved tee keeps its tee turf. A tee inside a mapped tee
    box gets none: the box is its pad."""
    shapes = [_polygon(b["outline_m"]) for b in boxes]
    placed = course_corrections.apply({"holes": holes, "regions": []}, {"holes": (corrections or {}).get("holes", {})})
    return [pad for hole in placed["holes"] if hole.get("tees_m") and len(hole["routing_m"]) >= 2
            for pad in tee_pads(hole["number"], hole["routing_m"],
                                {name: p for name, p in hole["tees_m"].items()
                                 if not any(s.Contains(_point(*p)) for s in shapes)})]


def _estimates(raw, corrections):
    """The author's features the map does not hold yet, and {feature ID: mapped ID} for those it now holds."""
    kept, mapped = [], {}
    for feature in course_corrections.features(corrections):
        shape = _polygon(feature["outline_m"])
        cover = next((r["id"] for r in raw if r["surface"] == feature["surface"] and
                      _polygon(r["outline_m"]).Intersection(shape).GetArea() >= ESTIMATE_MAPPED_SHARE * shape.GetArea()),
                     None)
        if cover:
            mapped[feature["id"]] = cover
        else:
            kept.append(feature)
    return kept, mapped


def _polygons(shape):
    """Polygons inside shape, with their holes."""
    if shape is None or shape.IsEmpty():
        return []
    kind = ogr.GT_Flatten(shape.GetGeometryType())
    if kind == ogr.wkbPolygon:
        return [shape]
    if kind in (ogr.wkbMultiPolygon, ogr.wkbGeometryCollection):
        return [p for i in range(shape.GetGeometryCount()) for p in _polygons(shape.GetGeometryRef(i))]
    return []


def _ring(shape, index):
    polygon = ogr.Geometry(ogr.wkbPolygon)
    polygon.AddGeometry(shape.GetGeometryRef(index).Clone())
    return polygon


def _held(rough, shape):
    return rough.Intersection(shape).GetArea() >= ROUGH_HOLD_SHARE * shape.GetArea()


def _rounded(shape, radius):
    """shape without the spikes and notches narrower than 2 * radius: an opening, then a closing. A hook traced into a
    mapped rough reads as a ragged tooth on its edge. A part narrower than that all along is kept as it is."""
    opened = shape.Buffer(-radius, 8).Buffer(radius, 8)
    for part in _parts(shape):
        if opened.IsEmpty() or not part.Intersects(opened):
            opened = part.Clone() if opened.IsEmpty() else opened.Union(part)
    return opened.Buffer(radius, 8).Buffer(-radius, 8)


def _join_bunkers(rough, bunkers):
    """(rough, joined): rough brought up to each bunker within BUNKER_REACH_M of its edge, from outside it or across
    it, and the indices of those bunkers in bunkers.

    The grass meets the sand on the hole's side, BUNKER_SEAM_M off, and the desert meets it behind. No outline may cross
    another, so a rough holding the sand would keep a rim of grass behind it: the sand is drawn on the desert instead.
    Mapped grass thinner than BUNKER_BACK_M left between the sand and the desert goes too, so a bunker just inside the
    edge joins as well. A bunker deeper inside is left as mapped, with the grass the author traced behind it."""
    joined = []
    for index, bunker in enumerate(bunkers):
        reach = bunker.Distance(rough.Boundary())
        if reach >= BUNKER_REACH_M or (rough.Contains(bunker) and reach >= BUNKER_BACK_M):
            continue
        joined.append(index)
        mapped, sand = rough, bunker.Buffer(BUNKER_SEAM_M, 8)
        gap = bunker.Distance(rough)
        # A bay of the sand opening onto the grass, across the gap, is a finger of grass; one opening onto the desert
        # stays desert. A bay's mouth is an arc reaching up to BUNKER_BAY_M into it.
        facing = rough.Buffer(gap + BUNKER_BAY_M, 4)
        bays = sand.Buffer(BUNKER_BAY_M, 8).Buffer(-BUNKER_BAY_M, 8).Difference(sand)
        fingers = [bay for bay in _parts(bays) if _opens_onto(bay, sand, facing)]
        solid = _union([sand] + fingers)
        # A closing this wide bridges the gap and fills the wedges where the rough's edge leaves the sand. It rolls on
        # the sand's seam, so the grass meets the seam tangent, and is kept near the bunker and to the side facing
        # the rough.
        radius = gap / 2 + 0.5
        closed = rough.Union(solid).Buffer(radius, 8).Buffer(-radius, 8)
        between = closed.Intersection(rough.Buffer(gap + 2 * radius, 8)).Intersection(bunker.Buffer(2 * radius, 8))
        rough = rough.Union(between).Union(solid).Difference(sand)
        # The mapped grass left in a strip between the sand and the desert; the grass filled in above is kept.
        near = bunker.Buffer(BUNKER_SEAM_M + BUNKER_BACK_M, 8)
        open_ground = near.Difference(rough)
        strip = open_ground.Buffer(BUNKER_BACK_M / 2, 8).Buffer(-BUNKER_BACK_M / 2, 8).Intersection(mapped)
        rough = rough.Difference(strip)
    return rough, joined


def _desert_round(bunker, rough):
    """The ground round a bunker that joined rough which the desert takes, so the desert holds the sand: from
    BUNKER_SEAM_EDGE_M off the sand, through the seam on the hole's side, out to GAP_M, where the desert's edge is back to
    ROUGH_GAP_M off the rough. Between, the strip of native ground beyond the rough narrows in BUNKER_TAPER_STEPS steps."""
    near = rough.Intersection(bunker.Buffer(2 * GAP_M + ROUGH_GAP_M, 4))
    parts = []
    for step in range(BUNKER_TAPER_STEPS + 1):
        share = step / BUNKER_TAPER_STEPS
        reach = BUNKER_SEAM_EDGE_M + (GAP_M - BUNKER_SEAM_EDGE_M) * share
        clear = BUNKER_SEAM_EDGE_M + (ROUGH_GAP_M - BUNKER_SEAM_EDGE_M) * share
        parts.append(bunker.Buffer(reach, 8).Difference(near.Buffer(clear, 4)) if not near.IsEmpty() else bunker.Buffer(reach, 8))
    return _union(parts)


def _seam(bunker, rough):
    """The seam between a bunker that joined rough and the rough, clear of both: native ground, which reads as grass."""
    width = 2 * BUNKER_SEAM_M
    return (bunker.Buffer(width, 8).Intersection(rough.Buffer(width, 4))
            .Difference(bunker.Buffer(BUNKER_SEAM_EDGE_M, 8)).Difference(rough.Buffer(BUNKER_SEAM_EDGE_M / 2, 4)))


def _opens_onto(bay, sand, ground):
    """Whether most of bay's mouth, the edge it does not share with sand, lies on ground."""
    mouth = bay.Boundary().Difference(sand.Buffer(0.01, 4))
    return mouth.Length() > 0 and mouth.Intersection(ground).Length() >= 0.5 * mouth.Length()


def _settle_rough(rough, surfaces):
    """rough grown round the surfaces it mostly holds that reach its edge, ROUGH_GAP_M clear of them, and cut back GAP_M
    from the rest near it.

    surfaces are (surface, shape) pairs. GAP_M leaves room for the bare ground's edge between a surface the rough gives
    way to and the rough, ROUGH_GAP_M from each, so the bare ground can hold it."""
    for _ in range(4):
        before = rough
        edge = rough.Boundary()
        near = [s for _, s in surfaces if s.Distance(edge) < GAP_M * 0.9]
        held = [s for s in near if _held(rough, s)]
        others = [s for s in near if not _held(rough, s)]
        if held:
            rough = rough.Union(_union([s.Buffer(ROUGH_GAP_M, 4) for s in held]))
        if others:
            rough = rough.Difference(_union([s.Buffer(GAP_M, 4) for s in others]))
        if rough.SymDifference(before).GetArea() < 1e-6:
            break
    return rough


def _owners(surfaces, holes):
    """(lines, owners): the holes' lines of play by number, and for each surface the number of the hole whose line lies
    nearest it (None when no hole has a line)."""
    lines = {h["number"]: _line(h["routing_m"]) for h in holes if len(h.get("routing_m", [])) >= 2}
    owners = [min(((s.Distance(line), number) for number, line in lines.items()), default=(0.0, None))[1]
              for s in surfaces]
    return lines, owners


def _rough_shaped_holes(ground, regions, holes):
    """The numbers of the holes that the rough regions among ground (shape_with_rough) shape."""
    roughs = [_polygon(r["outline_m"]) for r in ground if r["surface"] == "rough"]
    if not roughs:
        return set()
    shapes = [(r, _polygon(r["outline_m"])) for r in regions]
    _, owners = _owners([s for _, s in shapes], holes)
    return set().union(*(_shaped_holes(rough, shapes, owners) for rough in roughs))


def _shaped_holes(rough, shapes, owners):
    """The holes whose green or fairway rough mostly holds."""
    return {number for (region, s), number in zip(shapes, owners)
            if region["surface"] in ("green", "fairway") and number is not None and _held(rough, s)}


def shape_with_rough(regions, roughs, holes, water=()):
    """The ground the map's rough makes: the rough itself, and bare native ground round the play it shapes.

    regions are the cleaned surfaces, roughs the mapped golf=rough outlines, holes the layout's holes and water the
    lakes' outlines. Each surface belongs to the hole whose route lies nearest. A rough shapes the holes whose green or
    fairway it mostly holds, and their surfaces within NATIVE_REACH_M of it lose the rough band round them: bare
    native ground covers the band outside the rough, so the desert meets the rough's edge, and those of them outside
    it stand in the desert. Their bunkers within BUNKER_REACH_M of its edge join the rough, grass on the hole's side
    and desert behind (_join_bunkers). Other play and the lakes keep their band, BAND_REACH_M clear of bare ground;
    where the bare ground would ring them, a "native" region gives the native ground back. A rough held under another surface,
    such as a grass island in a bunker, is left out.

    Returns the regions in drawing order (bare and native ground, the larger first, then the rough) and, by hole
    number, the IDs of the shaped tees, greens and fairways that stand outside their rough.
    """
    shapes = [(r, _polygon(r["outline_m"])) for r in regions]
    surfaces = [s for _, s in shapes]
    lines, owners = _owners(surfaces, holes)

    done = set()

    def settle(rough):
        # The bunkers of the holes this rough shapes join it, once; every other surface is settled round.
        mine = _shaped_holes(rough, shapes, owners)
        theirs = [region["surface"] == "bunker" and number in mine for (region, _), number in zip(shapes, owners)]
        fresh = [i for i, t in enumerate(theirs) if t and i not in done]
        rough, joined = _join_bunkers(rough, [surfaces[i] for i in fresh])
        done.update(fresh[j] for j in joined)
        return _settle_rough(rough, [(r["surface"], s) for (r, s), t in zip(shapes, theirs) if not t])

    items = [(r["id"], p) for r in roughs
             for p in _parts(_rounded(_polygon(_smoothed(r["outline_m"], 1.0)), ROUGH_ROUNDING_M))]
    merged = [(ids[0], shape) for ids, shape in _merge_surface(items)]
    # Two roughs can meet once settled, round a surface one grows round and the other gives way to: they become one,
    # and settle again, so no two rough outlines cross.
    for _ in range(3):
        settled = [(rid, part) for rid, shape in merged for part in _parts(settle(shape))]
        merged = [(ids[0], shape) for ids, shape in _merge_surface(settled)]
        if len(merged) == len(settled):
            break
    rough, used = [], {}
    for rid, part in merged:
        if part.GetArea() >= MIN_AREA_M2:
            used[rid] = used.get(rid, 0) + 1
            rough.append((rid if used[rid] == 1 else f"{rid}#{used[rid]}", part))
    rough_regions = [{"id": rid, "surface": "rough", "outline_m": _outline(p.SimplifyPreserveTopology(0.02))}
                     for rid, p in rough]
    shaping = {}
    for index, (_, r) in enumerate(rough):
        for number in _shaped_holes(r, shapes, owners):
            shaping.setdefault(number, set()).add(index)
    shaped, unshaped, outside = [], [], {}
    for (region, s), number in zip(shapes, owners):
        mine = [rough[i][1] for i in sorted(shaping.get(number, ()))]
        # The hole's tees on its line of play stand in the desert however far back they are.
        if mine and (min(s.Distance(r) for r in mine) <= NATIVE_REACH_M or
                     (region["surface"] == "tee" and s.Distance(lines[number]) <= NATIVE_REACH_M)):
            shaped.append(s)
            if region["surface"] in ("tee", "green", "fairway") and not any(_held(r, s) for r in mine):
                outside.setdefault(number, []).append(region["id"])
        else:
            unshaped.append(s)
    if not shaped:
        return rough_regions, {}
    shaping_rough = [rough[i][1] for i in sorted(set().union(*shaping.values()))]
    zone = _union([s.Buffer(NATIVE_REACH_M, 8) for s in shaped + shaping_rough])
    clear = [s.Buffer(BAND_REACH_M, 8) for s in unshaped] + [_polygon(w).Buffer(BAND_REACH_M, 8) for w in water]
    bare = zone.Difference(_union([r.Buffer(ROUGH_GAP_M, 4) for _, r in rough] + clear)).SimplifyPreserveTopology(0.05)
    # The bare ground holds the bunkers that joined the rough, its edge running through the seam between their sand and
    # the rough as drawn. Kept clear of them, it left native ground behind the sand, where the band grew rough.
    joined = {id(surfaces[i]): surfaces[i] for i in done}
    drawn = _union([_polygon(r["outline_m"]) for r in rough_regions]) if joined else None
    if joined:
        hold = _union([_desert_round(b, drawn) for b in joined.values()]).Intersection(zone)
        bare = bare.Union(hold.Difference(_union(clear)) if clear else hold)
    # The bare ground holds the shaped play outside the rough, which is drawn over it, so the desert comes up to a tee
    # out in it. Where its edge would cut one, it keeps clear of it.
    for _ in range(3):
        cut = [s for s in shaped
               if bare.Boundary().Distance(s) < (BUNKER_SEAM_EDGE_M / 2 if id(s) in joined else ROUGH_GAP_M / 2)]
        if not cut:
            break
        bare = bare.Difference(_union([s.Buffer(GAP_M, 4) for s in cut]))
    # A hole in the bare ground that holds only rough and shaped play is bare too: they are drawn over it.
    drawn_over = _union([r for _, r in rough] + shaped).Buffer(GAP_M * 1.5, 4)
    ground, filled = [], []
    for polygon in _polygons(bare):
        if polygon.GetArea() < MIN_AREA_M2:
            continue
        ground.append(("bare", _ring(polygon, 0)))
        for index in range(1, polygon.GetGeometryCount()):
            hole = _ring(polygon, index)
            if hole.Difference(drawn_over).GetArea() >= MIN_AREA_M2:
                ground.append(("native", hole))
            else:
                filled.append(hole)
    # Where the bare ground lies under a joined bunker's rough too, its seam would show a line of desert between the
    # grass and the sand: native ground is drawn over it.
    for bunker in joined.values():
        if any(hole.Distance(bunker) < BUNKER_SEAM_M for hole in filled):
            ground.extend(("native", part) for part in _polygons(_seam(bunker, drawn)) if part.GetArea() > 1e-4)
    ground.sort(key=lambda item: -item[1].GetArea())  # A region drawn inside another is smaller than it.
    counts = {}
    regions_out = []
    for surface, shape in ground:
        counts[surface] = counts.get(surface, 0) + 1
        regions_out.append({"id": f"{surface}/{counts[surface]}", "surface": surface, "outline_m": _outline(shape)})
    return regions_out + rough_regions, outside


def make_layout(config, collection, slope_at=None, corrections=None):
    """The editable layout for config's holes; slope_at(x, y) reads the prepared ground in local metres.

    corrections is the author's corrections file; its features are added to the mapped surfaces and its tees place the
    tee pads. The rest of it is applied over the layout later (course_corrections.apply). A feature the map now holds
    (ESTIMATE_MAPPED_SHARE of it under a mapped surface of its kind) is left out and listed under "mapped_estimates",
    for the author to delete. Tee sets stand in the mapped tee boxes their tee=* tag names, or else that fit their
    yardage (box_tees); the others are placed along the route and kept TEE_WATER_CLEARANCE_M off the lakes
    (level_tees). A recipe with a "practice_ground" block has its practice range drawn too (practice_range.CourseRange).
    """
    slope_at = slope_at or (lambda _x, _y: 0.0)
    local = _local_transform(config)
    features = collection["features"]
    practice = None
    if config.get("practice_ground"):
        import practice_range  # It is built on this module, so it cannot be imported above.
        practice = practice_range.CourseRange(collection, local)
    range_ids = practice.ids if practice else set()
    raw, water, boundary, boxes = [], [], [], []
    for feature in features:
        shape = feature["geometry"]
        if shape["type"] != "Polygon":
            continue
        kind, outline = feature["properties"]["kind"], local(shape["coordinates"][0][:-1])
        if kind == "course_boundary":
            boundary = outline
        elif kind in WATER_KINDS:
            water.append({"id": feature["id"], "outline_m": outline})
        else:
            raw.append({"id": feature["id"], "surface": {"bunker": "bunker"}.get(kind, kind), "outline_m": outline})
        if kind == "tee" and feature["id"] not in range_ids and _polygon(outline).GetArea() <= TEE_BOX_MAX_AREA_M2:
            boxes.append({"outline_m": outline, "sets": tee_colours(feature["properties"].get("tee"))})
    estimates, mapped_estimates = _estimates(raw, corrections)
    raw += estimates
    greens = [r["outline_m"] for r in raw if r["surface"] == "green" and r["id"] not in range_ids]
    lakes = [_polygon(w["outline_m"]) for w in water]
    shores = [lake.Buffer(TEE_WATER_CLEARANCE_M, 4) for lake in lakes]

    def in_lake(x, y):
        return any(lake.Contains(_point(x, y)) for lake in lakes)

    def pad_wet_at(x, y):
        return any(shore.Contains(_point(x, y)) for shore in shores)
    # Out-of-bounds lines may follow the map's course boundary (the property line) even where a trial area replaces it.
    out_of_bounds = course_bounds.lines(config, local, boundary)
    if config.get("trial_boundary_lonlat"):
        boundary = local(config["trial_boundary_lonlat"])
    numbers = list(config.get("source_holes", range(1, config["hole_count"] + 1)))
    routes = {number: _route_m(features, number, local) for number in numbers}
    hole_boxes = boxes_by_hole(boxes, {number: (routes[number], _yards(config, number)[1]) for number in numbers})
    holes = [_hole(config, number, features, routes[number], greens, slope_at, pad_wet_at,
                   hole_boxes.get(number, []), in_lake) for number in numbers]
    pads = _pads(holes, corrections, boxes)
    if boundary:
        area = _polygon(boundary)
        water = [w for w in water if _polygon(w["outline_m"]).Intersects(area)]
    water = [{"id": w["id"], "outline_m": _outline(_polygon(_smoothed(w["outline_m"], 1.0)))} for w in water]
    regions = clean_regions(raw + pads)
    roughs, lake_outlines = [r for r in raw if r["surface"] == "rough"], [w["outline_m"] for w in water]
    if practice:
        drawn, ground, outside = practice.draw(regions, roughs, holes, lake_outlines)
        shaped = _rough_shaped_holes(ground, regions, holes + practice.lines) & set(numbers)
    else:
        ground, outside = shape_with_rough(regions, roughs, holes, lake_outlines)
        drawn = ground + regions
        shaped = _rough_shaped_holes(ground, regions, holes)
    for hole in holes:
        if hole["number"] in outside:
            hole["review"].append(f"outside the mapped rough, in bare desert: {', '.join(outside[hole['number']])}")
        if shaped and hole["number"] not in shaped:
            hole["review"].append(NO_ROUGH_NOTE)
    regions = drawn
    _check_separate(regions)
    layout = {"version": 2, "name": config["name"], "crs": config["crs"], "origin_m": config["origin_m"],
              "attribution": collection["attribution"], "license": collection["license"], "boundary_m": boundary,
              "holes": holes, "regions": regions, "water": water,
              "play_area_m": play_area(boundary, regions) if boundary else []}
    if out_of_bounds:
        layout["out_of_bounds"] = out_of_bounds
    if mapped_estimates:
        layout["mapped_estimates"] = mapped_estimates
    return layout
