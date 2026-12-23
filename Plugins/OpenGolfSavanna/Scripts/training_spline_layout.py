# SPDX-License-Identifier: MIT
"""Training's spline boundaries as ground faces, region outlines and the turf field, in terrain metres.

Runs under a system Python with shapely (TrainingSplines.py starts it). Boundaries are drawn in the editor: any number
of fairways, greens, fairway bunkers, greenside bunkers and tee boxes, and the collars and first cuts drawn by hand.
Every other collar and first cut follows the map building standard (course_layout.py):

- each green gets a collar FRINGE_WIDTH_M wide, narrowing to keep FRINGE_CLEARANCE_M from sand and the tee boxes but
  never below FRINGE_MIN_WIDTH_M, its corners rounded by FRINGE_ROUNDING_M;
- the fairway stops FAIRWAY_FRINGE_GAP_M short of the collars and GAP_M short of every bunker;
- each separate stretch of fairway gets a first cut training_turf.FIRST_CUT_WIDTH_M wide, which also fills the approach
  strip up to the collar;
- the water outlines supplied for mown banks get a first cut POND_CUT_WIDTH_M wide.

A collar or first cut drawn by hand replaces the standard one of the green or fairway it overlaps. Boundaries of one
kind join into one shape. Where kinds overlap, the higher kind in PRIORITY wins. All boundaries are noded together and
polygonized, so two faces that meet share the same points along their edge and their ground meshes meet exactly.
"""
import ast
import json
import re
import sys
from pathlib import Path

from shapely import polygonize, unary_union
from shapely.geometry import MultiPolygon, Polygon, box
from shapely.geometry.polygon import orient
from shapely.validation import explain_validity

HERE = Path(__file__).resolve().parent
COURSE_LAYOUT = HERE.parents[1] / 'OpenGolfCourse' / 'Scripts' / 'course_layout.py'
sys.path.insert(0, str(HERE))
import turf_mask  # noqa: E402
from training_spline_fit import fit_ring  # noqa: E402
from training_turf import FIRST_CUT_WIDTH_M  # noqa: E402


def standard():
    """The map building standard's numbers from course_layout.py, read as source: it imports GDAL, which this Python
    need not have."""
    names = ('GAP_M', 'FRINGE_WIDTH_M', 'FAIRWAY_FRINGE_GAP_M', 'FRINGE_CLEARANCE_M', 'FRINGE_MIN_WIDTH_M', 'FRINGE_ROUNDING_M')
    values = {node.targets[0].id: ast.literal_eval(node.value) for node in ast.parse(COURSE_LAYOUT.read_text()).body
              if isinstance(node, ast.Assign) and len(node.targets) == 1 and isinstance(node.targets[0], ast.Name)
              and node.targets[0].id in names}
    missing = set(names) - set(values)
    if missing:
        raise ValueError(f'course_layout.py no longer defines {sorted(missing)}')
    return values


STANDARD = standard()
# Boundary names as TrainingSplines.py samples them, and the kind tag of each.
KINDS = {'GreensideBunker': 'bunker', 'Bunker': 'bunker_fairway', 'Green': 'green', 'TeeBox': 'teebox', 'Collar': 'collar',
         'Fairway': 'fairway', 'FirstCut': 'first_cut'}
# Highest first: where boundaries overlap, the earlier kind's ground is built.
PRIORITY = ('bunker', 'bunker_fairway', 'green', 'teebox', 'collar', 'fairway', 'first_cut', 'rough')
DERIVED = ('Collar', 'FirstCut')
# Each needs at least one boundary: its region keeps the definition's settings for its surface.
REQUIRED = ('Fairway', 'Green', 'Bunker', 'GreensideBunker')
# Region outlines on the terrain definition, from the faces: SurfaceAt and the turf field's gradients read them.
REGION_KINDS = {'Fairway': ('fairway',), 'Fringe': ('collar', 'green'), 'Green': ('green',), 'Bunker': ('bunker_fairway',),
                'GreensideBunker': ('bunker',)}
# Faces smaller than this, left where hand-drawn boundaries nearly meet, still build; region outlines skip them.
SLIVER_M2 = 0.05
# Fitting a derived ring with spline handles keeps it this close (metres).
FIT_TOLERANCE_M = 0.01
# Width of a mown bank from the pond's edge.
POND_CUT_WIDTH_M = FIRST_CUT_WIDTH_M
# Where the faces changed by less than this, the grass is left alone (square metres).
CHANGE_M2 = 1e-4


def base_name(region):
    """A region's name without the number a second or later piece carries: Bunker2 is a Bunker."""
    return re.sub(r'\d+$', '', region)


def pieces(shape):
    if shape is None or shape.is_empty:
        return []
    return [p for p in (shape.geoms if hasattr(shape, 'geoms') else [shape]) if isinstance(p, Polygon) and not p.is_empty]


def polygon(label, points):
    shape = Polygon(points)
    if not shape.is_valid or shape.area < 0.01:
        raise ValueError(f'{label}: invalid outline ({explain_validity(shape)})')
    return shape


def filled(shape):
    return Polygon(shape.exterior)


def collar(green, obstacles):
    """The standard collar round one green, as one outline that holds it."""
    ring = green.buffer(STANDARD['FRINGE_WIDTH_M'])
    for obstacle in obstacles:
        ring = ring.difference(obstacle.buffer(STANDARD['FRINGE_CLEARANCE_M']))
    rounding = STANDARD['FRINGE_ROUNDING_M']
    ring = ring.buffer(-rounding).buffer(rounding).union(green.buffer(STANDARD['FRINGE_MIN_WIDTH_M']))
    return filled(max(pieces(ring), key=lambda p: p.area))


def first_cuts(fairway):
    """The standard first cut round each separate stretch of fairway, as outlines that hold it."""
    return [filled(p) for p in pieces(fairway.buffer(FIRST_CUT_WIDTH_M))]


def boundaries(data):
    """{name: [(label, Polygon)]} for every boundary drawn."""
    result = {}
    for boundary in data['boundaries']:
        if boundary['name'] not in KINDS:
            raise ValueError(f'{boundary["label"]}: unknown boundary kind {boundary["name"]}')
        result.setdefault(boundary['name'], []).append((boundary['label'], polygon(boundary['label'], boundary['points'])))
    for name in REQUIRED:
        if not result.get(name):
            label = {'Bunker': 'FairwayBunker'}.get(name, name)
            raise ValueError(f'The level needs at least one {label} boundary; duplicate one or undo the delete')
    return result


def shapes(data):
    """Every kind's shape, with the standard collars and first cuts, and the standard rings: {name: [(centre, Polygon)]}."""
    drawn = boundaries(data)
    union = {name: unary_union([shape for _, shape in drawn.get(name, [])]) if drawn.get(name) else None for name in KINDS}
    bunkers = pieces(union['Bunker']) + pieces(union['GreensideBunker'])
    tees = pieces(union['TeeBox']) or ([box(*data['tee'])] if data.get('tee') else [])
    rings = {'Collar': [], 'FirstCut': []}
    hand = [shape for _, shape in drawn.get('Collar', [])]
    collars = list(hand)
    for green in pieces(union['Green']):
        if not any(h.intersects(green) for h in hand):
            ring = collar(green, [*bunkers, *tees])
            collars.append(ring)
            rings['Collar'].append((green.centroid, ring))
    result = dict(union)
    result['Collar'] = unary_union(collars)
    fairway = union['Fairway'].difference(result['Collar'].buffer(STANDARD['FAIRWAY_FRINGE_GAP_M']))
    for bunker in bunkers:
        fairway = fairway.difference(bunker.buffer(STANDARD['GAP_M']))
    if fairway.is_empty:
        raise ValueError('Boundary_Fairway: the collar and bunker clearances leave no fairway')
    result['Fairway'] = fairway
    hand = [shape for _, shape in drawn.get('FirstCut', [])]
    cuts = list(hand)
    for cut in first_cuts(fairway):
        if not any(h.intersects(cut) for h in hand):
            cuts.append(cut)
            rings['FirstCut'].append((cut.centroid, cut))
    result['FirstCut'] = unary_union(cuts)
    # The water's mown bank: first cut from the water's edge out, as round a course pond. The water itself stays rough
    # ground, its bed and the cut at its edge carved into it.
    water = [polygon(f'Water{index + 1}', points) for index, points in enumerate(data.get('water') or [])]
    if water:
        pond = unary_union(water)
        result['FirstCut'] = unary_union([result['FirstCut'], pond.buffer(POND_CUT_WIDTH_M).difference(pond)])
    return {name: shape for name, shape in result.items() if shape is not None and not shape.is_empty}, rings


def overlay(kind_shapes, detail):
    """{kind: [Polygon]}: the shapes noded together, each piece given to the highest kind over it, and the detailed
    area's rest to rough. Neighbouring pieces share every point along their edge."""
    area = box(*detail)
    clipped = {kind: shape.intersection(area) for kind, shape in kind_shapes.items()}
    lines = unary_union([area.boundary] + [shape.boundary for shape in clipped.values() if not shape.is_empty])
    cells = {kind: [] for kind in PRIORITY}
    for cell in polygonize(lines.geoms if hasattr(lines, 'geoms') else [lines]).geoms:
        inside = cell.representative_point()
        kind = next((k for k in PRIORITY[:-1] if k in clipped and clipped[k].contains(inside)), 'rough')
        cells[kind].append(cell)
    faces = {}
    for kind, found in cells.items():
        if found:
            faces[kind] = [orient(p, 1.0) for p in pieces(unary_union(found))]
    return faces


def ring(polygon_):
    return [tuple(p) for p in polygon_.exterior.coords[:-1]]


def regions(faces, templates):
    """The definition's regions with the faces' outlines: [{name, base, surface, outline}], in the definition's order.
    A region the boundaries draw (REGION_KINDS) gets one entry per piece (Bunker, Bunker2, ...), with the first entry's
    surface; any other region is kept as it is. Pieces of different regions must nest or stay apart, the later region
    inside the earlier."""
    bases = [base_name(t['name']) for t in templates]
    missing = [name for name in REGION_KINDS if name not in bases]
    if missing:
        raise ValueError(f'The terrain definition has no {", ".join(missing)} region')
    found = {}
    for name, kinds in REGION_KINDS.items():
        big = [p for kind in kinds for p in faces.get(kind, ()) if p.area >= SLIVER_M2]
        if not big:
            raise ValueError(f'{name}: the other boundaries cover it completely')
        found[name] = sorted((filled(p) for p in pieces(unary_union(big))), key=lambda p: (-p.area, p.centroid.x, p.centroid.y))
    rank = {}
    for index, base in enumerate(bases):
        rank.setdefault(base, index)
    names = sorted(found, key=lambda n: rank[n])
    for i, first in enumerate(names):
        for second in names[i + 1:]:
            for a in found[first]:
                for b in found[second]:
                    if a.intersection(b).area >= 1e-6 and not b.buffer(-1e-6).within(a):
                        raise ValueError(f'{second}: its boundary crosses {first}; keep it inside or apart')
    result = []
    for template, base in zip(templates, bases):
        if base not in found:
            result.append({'name': template['name'], 'base': template['name'], 'surface': template.get('surface'),
                           'outline': [tuple(p) for p in template.get('outline', [])]})
            continue
        if any(r['base'] == base for r in result):
            continue  # A later piece from an earlier build: this build's pieces are already in.
        for index, piece in enumerate(found[base]):
            result.append({'name': base if index == 0 else f'{base}{index + 1}', 'base': base,
                           'surface': template.get('surface'), 'outline': ring(orient(piece, 1.0))})
    return result


def changed(previous, faces):
    """Boxes [x0, y0, x1, y1] around every place a kind's ground differs from the previous faces; the whole detailed
    area when there were none."""
    if not previous:
        return None
    old = {}
    for face in previous:
        old.setdefault(face['kind'], []).append(Polygon(face['loops'][0], face['loops'][1:]))
    boxes = []
    for kind in set(old) | set(faces):
        before = unary_union(old.get(kind, [])) if old.get(kind) else Polygon()
        after = unary_union(faces.get(kind, [])) if faces.get(kind) else Polygon()
        for part in pieces(before.symmetric_difference(after)):
            if part.area >= CHANGE_M2:
                boxes.append(list(part.bounds))
    return boxes


def layout(data):
    """faces: [{kind, loops}] (outer loop anticlockwise first, holes clockwise); regions: [{name, base, surface, outline}];
    rings: {Collar, FirstCut: [{center, handles}]} for the standard rings; changed: boxes around what changed, or None
    for everything; spec: the turf field's outlines."""
    kind_shapes, standard_rings = shapes(data)
    faces = overlay({KINDS[name]: shape for name, shape in kind_shapes.items()}, data['detail'])
    templates = data.get('regions') or [{'name': name, 'surface': None} for name in REGION_KINDS]
    region_list = regions(faces, templates)
    result = {'faces': [{'kind': kind, 'loops': [ring(p)] + [[tuple(q) for q in hole.coords[:-1]] for hole in p.interiors]}
                        for kind in PRIORITY for p in faces.get(kind, ())],
              'regions': region_list,
              'rings': {name: [{'center': [c.x, c.y], 'handles': [[list(p), list(a), list(b)] for p, a, b in
                                                                   fit_ring(ring(orient(shape, 1.0)), FIT_TOLERANCE_M)]}
                               for c, shape in found] for name, found in standard_rings.items()},
              'spec': {'default_surface': data.get('default_surface'),
                       'regions': [{'surface': r['surface'], 'outline': [list(p) for p in r['outline']]} for r in region_list]}}
    result['changed'] = changed(data.get('previous'), faces)
    return result


def prepare(folder):
    data = json.loads((folder / 'input.json').read_text())
    result = layout(data)
    turf_mask.write_field(result['spec'], folder / 'T_CourseSurfaceField.tga')
    (folder / 'layout.json').write_text(json.dumps(result))


if __name__ == '__main__':
    prepare(Path(sys.argv[1]))
