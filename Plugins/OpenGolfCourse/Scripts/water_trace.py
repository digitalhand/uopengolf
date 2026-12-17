# SPDX-License-Identifier: MIT
"""Move marked stretches of a course lake's outline onto a line the author traced over an aerial view.

The author draws the real waterline in red over a screenshot of an aerial view (taken at any heading and a slight
tilt, with no coordinates) and names the stretches of the course's lake that are wrong. This lines the trace up with
the course on the rest of the outline, which the author calls close, and moves only the named stretches onto it:

1. The red line is found in the image and traced at the middle of its stroke.
2. The image is placed on the course by its sand bunkers: pale blobs matched to the layout's bunkers (a similarity,
   found by RANSAC from a first fit of the trace on the outline). The author judges the lake against the course
   round it, and a lake's map data can sit a few metres off the course's other features. Where too few bunkers show,
   the trace is fitted on the outline itself (trimmed ICP, similarity then projective), leaving out the stretches.
3. Each named stretch is the run of the outline round its seed that stands apart from the trace, between the places
   they cross; the trace replaces it there, eased into the outline at both ends. Every other vertex is kept exactly.

Outside Unreal, with NumPy and shapely, the Python training_spline_layout.py runs under (Docs/TurfBoundaries.md).
The image is read here (8-bit PNG), so no imaging library is needed:

    PYTHONPATH=Saved/TrainingSplinePython python water_trace.py HunterRanch --image <screenshot.png> --heading -28 --seed-px 340,288 --seed-px 255,600
    python water_trace.py HunterRanch ... --write     also writes the outline into the course's corrections.json

It writes Saved/CourseDesign/<Course>/water_trace_overlay.png (the outlines over the image and over the layout) and
water_trace_report.json. Layout metres are x east, y north (source_layout.json).
"""
import argparse
import json
import math
from pathlib import Path
import struct
import sys
import zlib

import numpy as np

HERE = Path(__file__).resolve().parent
PROJECT = HERE.parents[2]
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(PROJECT / 'Assets' / 'Scripts'))

# The stretch a seed names runs while the outline stands further than this from the trace...
APART_M = 1.5
# ...out to where it comes back within this, which is where the trace takes over.
JOIN_M = 0.6
# The trace is eased into the outline over this much of its length at each end of a stretch.
EASE_M = 3.0
# Spacing of the moved stretch's vertices.
STEP_M = 0.5
# Matches further apart than this are left out of each ICP step, as are the worst TRIM of the rest.
MATCH_LIMIT_M = 8.0
TRIM = 0.25
# The outline round each seed is left out of the fit, out to this distance.
SEED_CLEAR_M = 35.0
# Each stretch's trace is laid on the shore this far round its seed (past SEED_CLEAR_M), so it joins it.
LOCAL_REACH_M = 100.0
# The fit is poor when the close stretches part from the trace by more than this (median), overall or round a
# stretch.
FIT_LIMIT_M = 2.0
# Bunkers are looked for this far round where the fit puts them, as pale blobs found at each of these limits
# (darkest channel at least, channel spread at most): a bright bunker merges with a path at the looser one.
BUNKER_SEARCH_M = 25.0
BLOB_LIMITS = ((175, 45), (160, 60))
# Anchoring on bunkers: a blob within ANCHOR_SEARCH_M of a bunker (on the first fit) may be it; a bunker is matched
# within ANCHOR_INLIER_M; at least ANCHOR_MIN bunkers must match, none missing by more than BUNKER_MISS_M.
ANCHOR_SEARCH_M = 30.0
ANCHOR_INLIER_M = 5.0
ANCHOR_MIN = 3
BUNKER_MISS_M = 3.0
# Course surfaces the moved water is checked against (m2 it newly covers), sampled on this grid.
COVER_SURFACES = ('green', 'fringe', 'tee', 'bunker', 'fairway')
COVER_STEP_M = 0.5
# A moved shore keeps this far off these surfaces, and off the teeing ground round a tee box (whatever surface holds it):
# water and its bank never cut into a tee, green, fringe or bunker. The margin leaves room for a natural bank's face and
# soil, and for the slope a bank taller than its face is graded down at (1 in 2, FOpenGolfWaterBed::GradeReachM): at 2 m
# a green looked to fall into the water and a teeing ground was cut. Other fairway may run into water, as round a real
# pond.
DRY_SURFACES = ('green', 'fringe', 'tee', 'bunker')
DRY_MARGIN_M = 4.0
# A moved shore has no corner sharper than this (the turn over CORNER_SPAN_M either side): each is rounded with a smooth
# curve FILLET_M either side of it, where the shore meets the kept outline too.
CORNER_DEG = 35.0
CORNER_SPAN_M = 1.5
FILLET_M = 6.0


# ---- PNG ----------------------------------------------------------------------------------------------------------

def read_png(path):
    """An 8-bit RGB or RGBA PNG as an (height, width, 3) uint8 array."""
    data = Path(path).read_bytes()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        raise ValueError(f'{path} is not a PNG')
    pos, idat, header = 8, bytearray(), None
    while pos < len(data):
        length, kind = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + length]
        if kind == b'IHDR':
            header = struct.unpack('>IIBBBBB', body)
        elif kind == b'IDAT':
            idat += body
        pos += 12 + length
    width, height, depth, colour, _, _, interlace = header
    if depth != 8 or colour not in (2, 6) or interlace:
        raise ValueError(f'{path}: only 8-bit, non-interlaced RGB or RGBA PNGs are read')
    channels = 3 if colour == 2 else 4
    raw = np.frombuffer(zlib.decompress(bytes(idat)), np.uint8).reshape(height, 1 + width * channels)
    stride = width * channels
    out = np.zeros((height, stride), np.int32)
    previous = np.zeros(stride, np.int32)
    for y in range(height):
        kind, line = raw[y, 0], raw[y, 1:].astype(np.int32)
        if kind == 0:
            row = line
        elif kind == 1:
            row = _unsub(line, channels)
        elif kind == 2:
            row = (line + previous) & 0xFF
        elif kind == 3:
            row = _unaverage(line, previous, channels)
        elif kind == 4:
            row = _unpaeth(line, previous, channels)
        else:
            raise ValueError(f'{path}: unknown PNG filter {kind}')
        out[y] = row
        previous = row
    return out.reshape(height, width, channels)[..., :3].astype(np.uint8)


def _unsub(line, bpp):
    row = line.reshape(-1, bpp)
    return (np.cumsum(row, axis=0) & 0xFF).reshape(-1)


def _unaverage(line, previous, bpp):
    row = line.tolist()
    up = previous.tolist()
    for i in range(len(row)):
        left = row[i - bpp] if i >= bpp else 0
        row[i] = (row[i] + ((left + up[i]) >> 1)) & 0xFF
    return np.array(row, np.int32)


def _unpaeth(line, previous, bpp):
    row = line.tolist()
    up = previous.tolist()
    for i in range(len(row)):
        a = row[i - bpp] if i >= bpp else 0
        b = up[i]
        c = up[i - bpp] if i >= bpp else 0
        p = a + b - c
        pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
        row[i] = (row[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 0xFF
    return np.array(row, np.int32)


def write_png(path, image):
    """An (height, width, 3) uint8 array as an RGB PNG."""
    height, width, _ = image.shape
    raw = b''.join(b'\x00' + image[y].astype(np.uint8).tobytes() for y in range(height))

    def chunk(kind, body):
        return struct.pack('>I', len(body)) + kind + body + struct.pack('>I', zlib.crc32(kind + body) & 0xFFFFFFFF)

    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', width, height, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


# ---- Finding the trace --------------------------------------------------------------------------------------------

def red_mask(image):
    r, g, b = (image[..., i].astype(int) for i in range(3))
    return (r > 150) & (r - g > 90) & (r - b > 90)


def _dilate(mask, steps=1):
    out = mask.copy()
    for _ in range(steps):
        grown = out.copy()
        grown[1:] |= out[:-1]
        grown[:-1] |= out[1:]
        grown[:, 1:] |= out[:, :-1]
        grown[:, :-1] |= out[:, 1:]
        out = grown
    return out


def _flood_outside(walls):
    """Pixels reached from the image border without crossing walls (4-connected)."""
    height, width = walls.shape
    reached = np.zeros_like(walls)
    frontier = np.zeros_like(walls)
    frontier[0, :] = frontier[-1, :] = True
    frontier[:, 0] = frontier[:, -1] = True
    frontier &= ~walls
    while frontier.any():
        reached |= frontier
        grown = np.zeros_like(frontier)
        grown[1:] |= frontier[:-1]
        grown[:-1] |= frontier[1:]
        grown[:, 1:] |= frontier[:, :-1]
        grown[:, :-1] |= frontier[:, 1:]
        frontier = grown & ~walls & ~reached
    return reached


def _largest_component(mask):
    """The largest 4-connected component of mask."""
    labels = np.zeros(mask.shape, np.int32)
    best, best_size, label = None, 0, 0
    for start in zip(*np.nonzero(mask)):
        if labels[start]:
            continue
        label += 1
        stack, members = [start], []
        labels[start] = label
        while stack:
            y, x = stack.pop()
            members.append((y, x))
            for ny, nx in ((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)):
                if 0 <= ny < mask.shape[0] and 0 <= nx < mask.shape[1] and mask[ny, nx] and not labels[ny, nx]:
                    labels[ny, nx] = label
                    stack.append((ny, nx))
        if len(members) > best_size:
            best, best_size = label, len(members)
    return labels == best if best else mask & False


def _trace_boundary(mask):
    """The outer boundary of a 4-connected region as an ordered ring of pixel-corner points (x right, y down),
    walked with the region on the left in image axes."""
    padded = np.pad(mask, 1)
    # Directed edges between pixel corners, each with the region on its left (looking along it, y down).
    edges = {}
    ys, xs = np.nonzero(padded[1:-1, 1:-1])
    for y, x in zip(ys + 1, xs + 1):
        if not padded[y - 1, x]:
            edges[(x, y)] = (x - 1, y)          # top edge, walked west
        if not padded[y + 1, x]:
            edges[(x - 1, y + 1)] = (x, y + 1)  # bottom edge, walked east
        if not padded[y, x - 1]:
            edges[(x - 1, y)] = (x - 1, y + 1)  # left edge, walked south
        if not padded[y, x + 1]:
            edges[(x, y + 1)] = (x, y)          # right edge, walked north
    # Walk from the top-left corner, which lies on the outer boundary.
    start = min(edges, key=lambda p: (p[1], p[0]))
    ring, point = [start], edges[start]
    while point != start and len(ring) <= len(edges):
        ring.append(point)
        point = edges[point]
    return np.array(ring, float) - 1.0


def _smooth(ring, passes):
    for _ in range(passes):
        ring = (np.roll(ring, 1, 0) + 2 * ring + np.roll(ring, -1, 0)) / 4
    return ring


def _normals(ring):
    """Unit normals pointing to the right of the walk."""
    tangent = np.roll(ring, -1, 0) - np.roll(ring, 1, 0)
    tangent /= np.maximum(np.linalg.norm(tangent, axis=1, keepdims=True), 1e-9)
    return np.stack([tangent[:, 1], -tangent[:, 0]], axis=1)


def traced_line(image):
    """The red line in image as a closed ring (pixels, x right, y down) along the middle of its stroke, and the
    stroke's width (pixels)."""
    red = red_mask(image)
    if red.sum() < 50:
        raise ValueError('No red line found in the image')
    walls = _dilate(red, 1)
    inside = _largest_component(~_flood_outside(walls))
    ring = _trace_boundary(inside)
    perimeter = np.linalg.norm(np.diff(np.vstack([ring, ring[:1]]), axis=0), axis=1).sum()
    width = float(red.sum() / max(perimeter, 1.0))
    ring = _smooth(ring, 6)
    # The boundary runs round the stroke's outer edge (grown by one pixel): in by half the stroke, to its middle.
    # Inward is whichever side of the walk shrinks the ring.
    normals = _normals(ring)
    inward = normals if abs(area(ring + normals)) < abs(area(ring)) else -normals
    return untangled(ring + inward * (width / 2 + 1.0)), width


def untangled(ring):
    """ring with the small loops a sharp notch folds into when it is pulled in to the stroke's middle taken out: the
    largest simple ring of its area, in the same direction."""
    from shapely.geometry import Polygon
    shape = Polygon(ring)
    if shape.is_valid:
        return ring
    shape = shape.buffer(0)
    if shape.geom_type != 'Polygon':
        shape = max(shape.geoms, key=lambda g: g.area)
    out = np.array(shape.exterior.coords)[:-1]
    return out if (area(out) > 0) == (area(ring) > 0) else out[::-1]


# ---- Geometry -----------------------------------------------------------------------------------------------------

def area(ring):
    x, y = ring[:, 0], ring[:, 1]
    return 0.5 * float(np.dot(x, np.roll(y, -1)) - np.dot(np.roll(x, -1), y))


def resample(ring, step, closed=True):
    """Points every step along a ring (closed) or a polyline."""
    points = np.vstack([ring, ring[:1]]) if closed else ring
    lengths = np.linalg.norm(np.diff(points, axis=0), axis=1)
    along = np.concatenate([[0.0], np.cumsum(lengths)])
    total = along[-1]
    count = max(int(math.ceil(total / step)), 1)
    stops = np.linspace(0.0, total, count + (0 if closed else 1), endpoint=not closed)
    return np.stack([np.interp(stops, along, points[:, 0]), np.interp(stops, along, points[:, 1])], axis=1)


def closest_on(points, ring):
    """For each point, the closest point on the closed polyline ring, its distance and the segment index."""
    a = ring
    b = np.roll(ring, -1, 0)
    d = b - a
    length2 = np.maximum((d * d).sum(1), 1e-12)
    out = np.empty_like(points)
    dist = np.empty(len(points))
    index = np.empty(len(points), int)
    for i, p in enumerate(points):
        t = np.clip(((p - a) * d).sum(1) / length2, 0.0, 1.0)
        q = a + d * t[:, None]
        e = ((q - p) ** 2).sum(1)
        k = int(np.argmin(e))
        out[i], dist[i], index[i] = q[k], math.sqrt(e[k]), k
    return out, dist, index


def homography(source, target):
    """The 3x3 projective map taking source points to target points (least squares, normalised DLT)."""
    def normaliser(points):
        centre = points.mean(0)
        scale = math.sqrt(2) / max(np.linalg.norm(points - centre, axis=1).mean(), 1e-12)
        return np.array([[scale, 0, -scale * centre[0]], [0, scale, -scale * centre[1]], [0, 0, 1]])

    ts, tt = normaliser(source), normaliser(target)
    s = apply(ts, source)
    t = apply(tt, target)
    rows = []
    for (x, y), (u, v) in zip(s, t):
        rows.append([-x, -y, -1, 0, 0, 0, u * x, u * y, u])
        rows.append([0, 0, 0, -x, -y, -1, v * x, v * y, v])
    _, _, vt = np.linalg.svd(np.array(rows))
    h = vt[-1].reshape(3, 3)
    h = np.linalg.inv(tt) @ h @ ts
    return h / h[2, 2]


def affine(source, target):
    """The 3x3 affine map taking source to target, least squares."""
    a = np.hstack([source, np.ones((len(source), 1))])
    solution, *_ = np.linalg.lstsq(a, target, rcond=None)
    m = np.eye(3)
    m[:2, :] = solution.T
    return m


# Image y runs down and north up, so the map from an image to the layout mirrors.
MIRROR = np.diag([1.0, -1.0, 1.0])


def similarity(source, target, mirror=False):
    """The 3x3 similarity (scale, rotation, shift) taking source to target, least squares; with mirror, after
    mirroring the source's y."""
    if mirror:
        return similarity(source * np.array([1.0, -1.0]), target) @ MIRROR
    sc, tc = source.mean(0), target.mean(0)
    s, t = source - sc, target - tc
    u, sigma, vt = np.linalg.svd(t.T @ s)
    rotation = u @ np.diag([1.0, np.sign(np.linalg.det(u @ vt))]) @ vt
    scale = sigma.sum() / max((s * s).sum(), 1e-12)
    m = np.eye(3)
    m[:2, :2] = scale * rotation
    m[:2, 2] = tc - scale * rotation @ sc
    return m


def apply(matrix, points):
    p = np.hstack([points, np.ones((len(points), 1))]) @ matrix.T
    return p[:, :2] / p[:, 2:3]


# ---- Fitting ------------------------------------------------------------------------------------------------------

def initial_fit(trace_px, outline_m, heading_deg):
    """Image pixels to layout metres: the view's heading turned back, then the trace's area and centroid on the
    outline's. heading_deg is the view's heading (Google Earth's h), degrees clockwise from north."""
    # Image right/down to east/north for a view facing heading_deg: up is that heading.
    h = math.radians(heading_deg)
    turn = np.array([[math.cos(h), math.sin(h)], [-math.sin(h), math.cos(h)]])
    flip = np.array([[1.0, 0.0], [0.0, -1.0]])
    rotated = trace_px @ (turn @ flip).T
    scale = math.sqrt(abs(area(outline_m)) / max(abs(area(rotated)), 1e-9))
    m = np.eye(3)
    m[:2, :2] = scale * turn @ flip
    shift = _centroid(outline_m) - scale * _centroid(rotated)
    m[:2, 2] = shift
    return m


def _centroid(ring):
    x, y = ring[:, 0], ring[:, 1]
    cross = x * np.roll(y, -1) - np.roll(x, -1) * y
    a = cross.sum() / 2
    return np.array([((x + np.roll(x, -1)) * cross).sum(), ((y + np.roll(y, -1)) * cross).sum()]) / (6 * a)


# ICP stages: (kind, steps). A tilted view's scale changes across it, which only the projective stage follows.
STAGES = (('similarity', 25), ('affine', 15), ('homography', 25))
# A projective map that changes the scale across the trace by more than this is not a slightly tilted view: the
# affine map is kept instead.
MAX_TILT_SCALE = 0.35


def _clear_of(points, seeds):
    keep = np.ones(len(points), bool)
    for seed in seeds:
        keep &= np.linalg.norm(points - seed, axis=1) > SEED_CLEAR_M
    return keep


def _scale_spread(matrix, points):
    """How much the map's local scale varies over points: (largest - smallest) / smallest."""
    w = points @ matrix[2, :2] + matrix[2, 2]
    scales = 1.0 / np.abs(w) ** 1.5
    return float(scales.max() / scales.min() - 1.0)


def fit(trace_px, outline_m, start, seeds):
    """Trimmed ICP from image pixels to layout metres, leaving out the outline within SEED_CLEAR_M of any seed: a
    similarity first, then affine, then projective. Returns the map and the distances of the close stretches."""
    dense = resample(outline_m, 0.5)
    target = dense[_clear_of(dense, seeds)]
    sample = resample(trace_px, 2.0)
    matrix = start
    for kind, steps in STAGES:
        for _ in range(steps):
            mapped = apply(matrix, sample)
            near = _clear_of(mapped, seeds)
            nearest = _nearest(mapped[near], target)
            gap = np.linalg.norm(mapped[near] - nearest, axis=1)
            limit = float(np.quantile(gap, 1 - TRIM))
            if kind != 'similarity':
                limit = min(limit, MATCH_LIMIT_M)
            use = gap <= limit
            source, goal = sample[near][use], nearest[use]
            if kind == 'similarity':
                candidate = similarity(source, goal, mirror=True)
            elif kind == 'affine':
                candidate = affine(source, goal)
            else:
                candidate = homography(source, goal)
                if _scale_spread(candidate, sample) > MAX_TILT_SCALE:
                    break
            matrix = candidate
    mapped = apply(matrix, sample)
    _, gaps, _ = closest_on(mapped[_clear_of(mapped, seeds)], outline_m)
    return matrix, gaps


def _nearest(points, cloud):
    out = np.empty_like(points)
    for start in range(0, len(points), 256):
        chunk = points[start:start + 256]
        d = ((chunk[:, None, :] - cloud[None, :, :]) ** 2).sum(2)
        out[start:start + 256] = cloud[np.argmin(d, axis=1)]
    return out


def bunker_blobs(image, darkest=175, spread=45, min_px=40, max_px=4000):
    """Centroids (pixels) of pale, compact blobs: sand bunkers. Long thin ones (cart paths) are left out."""
    rgb = image.astype(int)
    pale = (rgb.min(2) > darkest) & (rgb.max(2) - rgb.min(2) < spread)
    labels = np.zeros(pale.shape, np.int32)
    found, label = [], 0
    for start in zip(*np.nonzero(pale)):
        if labels[start]:
            continue
        label += 1
        stack, members = [start], []
        labels[start] = label
        while stack:
            y, x = stack.pop()
            members.append((y, x))
            for ny, nx in ((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)):
                if 0 <= ny < pale.shape[0] and 0 <= nx < pale.shape[1] and pale[ny, nx] and not labels[ny, nx]:
                    labels[ny, nx] = label
                    stack.append((ny, nx))
        if not min_px <= len(members) <= max_px:
            continue
        pts = np.array(members, float)
        span = pts.max(0) - pts.min(0) + 1
        # A bunker fills a fair share of its box; a path's box is mostly empty.
        if len(members) / (span[0] * span[1]) > 0.45 and max(span) / max(min(span), 1) < 3.5:
            found.append(pts.mean(0)[::-1])
    return np.array(found).reshape(-1, 2)


def all_blobs(image):
    """Bunker blobs at every BLOB_LIMITS, one centroid per blob found at several."""
    found = []
    for limits in BLOB_LIMITS:
        for point in bunker_blobs(image, *limits):
            if all(np.linalg.norm(point - other) > 6 for other in found):
                found.append(point)
    return np.array(found).reshape(-1, 2)


def course_bunkers(layout):
    return [(r['id'], np.array(r['outline_m'], float).mean(0)) for r in layout['regions'] if r['surface'] == 'bunker']


def anchor_on_bunkers(image, layout, first):
    """Image pixels to layout metres from the bunkers the image shows: RANSAC over blob-bunker pairs near where the
    first fit puts them, then a least-squares similarity on every bunker matched. Returns the map and the matches, or
    (None, matches) when fewer than ANCHOR_MIN bunkers match."""
    blobs = all_blobs(image)
    if len(blobs) < 2:
        return None, []
    blobs_m = apply(first, blobs)
    bunkers = course_bunkers(layout)
    centres = np.array([c for _, c in bunkers])
    candidates = [(b, j) for b, centre in enumerate(centres) for j in range(len(blobs))
                  if np.linalg.norm(blobs_m[j] - centre) <= ANCHOR_SEARCH_M]
    first_scale = math.sqrt(abs(np.linalg.det(first[:2, :2])))

    def matches(matrix):
        mapped = apply(matrix, blobs)
        found = []
        for b, centre in enumerate(centres):
            miss = np.linalg.norm(mapped - centre, axis=1)
            j = int(np.argmin(miss))
            if miss[j] <= ANCHOR_INLIER_M:
                found.append((b, j, float(miss[j])))
        return found

    best, best_score = None, (0, 0.0)
    for k, (b1, j1) in enumerate(candidates):
        for b2, j2 in candidates[k + 1:]:
            if b1 == b2 or j1 == j2:
                continue
            matrix = similarity(blobs[[j1, j2]], centres[[b1, b2]], mirror=True)
            if not 0.7 < math.sqrt(abs(np.linalg.det(matrix[:2, :2]))) / first_scale < 1.4:
                continue
            found = matches(matrix)
            score = (len(found), -sum(m for _, _, m in found))
            if score > best_score:
                best, best_score = found, score
    if not best or len(best) < 2:
        return None, []
    for _ in range(3):
        matrix = similarity(blobs[[j for _, j, _ in best]], centres[[b for b, _, _ in best]], mirror=True)
        best = matches(matrix)
    report = [{'bunker': bunkers[b][0], 'image_px': [round(float(v), 1) for v in blobs[j]], 'miss_m': round(m, 2)}
              for b, j, m in best]
    return (matrix if len(best) >= ANCHOR_MIN else None), report


def contains_many(ring, points):
    """Which points lie inside the closed ring (ray casting, vectorised over the points)."""
    x, y = points[:, 0], points[:, 1]
    inside = np.zeros(len(points), bool)
    for (x1, y1), (x2, y2) in zip(ring, np.roll(ring, -1, 0)):
        if y1 == y2:
            continue
        crosses = (y1 > y) != (y2 > y)
        at = (x2 - x1) * (y - y1) / (y2 - y1) + x1
        inside ^= crosses & (x < at)
    return inside


def dry_regions(layout):
    """The regions water keeps off: DRY_SURFACES, and any region holding a tee box (its teeing ground)."""
    regions = [r for r in layout['regions'] if len(r['outline_m']) >= 3]
    tees = [np.array(r['outline_m'], float).mean(0) for r in regions if r['surface'] == 'tee']
    return [r for r in regions if r['surface'] in DRY_SURFACES
            or any(contains(np.array(r['outline_m'], float), t) for t in tees)]


def _along(ring):
    """Arc length at each vertex of a closed ring, and its total."""
    seg = np.linalg.norm(np.roll(ring, -1, 0) - ring, axis=1)
    return np.concatenate([[0.0], np.cumsum(seg)[:-1]]), float(seg.sum())


def _at(ring, along, total, s):
    """The point at arc length s round the closed ring."""
    s %= total
    k = int(np.searchsorted(along, s, side='right') - 1)
    a, b = ring[k], ring[(k + 1) % len(ring)]
    seg = np.linalg.norm(b - a)
    return a + (b - a) * ((s - along[k]) / seg if seg > 0 else 0.0)


def _turn(ring, along, total, i, span=CORNER_SPAN_M):
    """How far the shore turns at vertex i (degrees), from span before it to span after."""
    p = ring[i]
    before = p - _at(ring, along, total, along[i] - span)
    after = _at(ring, along, total, along[i] + span) - p
    nb, na = np.linalg.norm(before), np.linalg.norm(after)
    if nb < 1e-9 or na < 1e-9:
        return 0.0
    return math.degrees(math.acos(max(-1.0, min(1.0, float(before @ after) / (nb * na)))))


def _fillet(ring, i, radius):
    """ring with the stretch within radius of vertex i (along it) replaced by a cubic Hermite curve, along the shore's
    tangents at its ends. Returns the ring, starting just past the curve, and the curve's length in vertices (last)."""
    ring = np.roll(ring, -i, 0)
    along, total = _along(ring)
    a, b = _at(ring, along, total, -radius), _at(ring, along, total, radius)
    ta = a - _at(ring, along, total, -radius - 1.0)
    tb = _at(ring, along, total, radius + 1.0) - b
    ta, tb = ta / max(np.linalg.norm(ta), 1e-9), tb / max(np.linalg.norm(tb), 1e-9)
    size = float(np.linalg.norm(b - a))
    count = max(int(math.ceil(2 * radius / STEP_M)), 4)
    t = np.linspace(0.0, 1.0, count + 1)[:, None]
    curve = ((2 * t ** 3 - 3 * t ** 2 + 1) * a + (t ** 3 - 2 * t ** 2 + t) * size * ta
             + (-2 * t ** 3 + 3 * t ** 2) * b + (t ** 3 - t ** 2) * size * tb)
    middle = ring[(along > radius) & (along < total - radius)]
    return np.vstack([middle, curve]), len(curve)


FILLET_TRIES_M = (FILLET_M, 4.0, 2.5, 1.5)


def round_corners(ring, changed, dry=None, limit=CORNER_DEG):
    """ring with each corner sharper than limit within FILLET_M of a changed vertex (changed: a mask) rounded once by a
    Hermite fillet (_fillet): the widest of FILLET_TRIES_M that keeps the ring simple and brings the water no closer to
    dry (a shapely geometry, optional). Vertices further than the fillet from any change are kept exactly. Returns the
    ring, its changed mask and how many corners were rounded."""
    from shapely.geometry import Polygon
    ring, changed = np.array(ring, float), np.array(changed, bool)
    done = np.zeros(len(ring), bool)
    wet = (lambda r: Polygon(r).intersection(dry).area) if dry is not None else (lambda r: 0.0)
    rounded = 0
    while True:
        along, total = _along(ring)
        reach = np.zeros(len(ring), bool)
        for s in along[changed]:
            gap = np.abs(along - s)
            reach |= np.minimum(gap, total - gap) <= FILLET_M
        sharp = [(t, i) for i in np.nonzero(reach & ~done)[0] if (t := _turn(ring, along, total, i)) > limit]
        if not sharp:
            return ring, changed, rounded
        _, i = max(sharp)
        before = wet(ring)
        for radius in FILLET_TRIES_M:
            candidate, length = _fillet(ring, i, radius)
            shape = Polygon(candidate)
            if shape.is_valid and wet(candidate) <= before + 0.01:
                rolled_changed, rolled_done = np.roll(changed, -i), np.roll(done, -i)
                keep = (lambda al, tot: (al > radius) & (al < tot - radius))(*_along(np.roll(ring, -i, 0)))
                ring = candidate
                changed = np.concatenate([rolled_changed[keep], np.ones(length, bool)])
                done = np.concatenate([rolled_done[keep], np.ones(length, bool)])
                rounded += 1
                break
        else:
            done[i] = True


def keep_dry(outline, moved, layout, margin=DRY_MARGIN_M):
    """moved with the dry regions it newly covers cut out of it, margin round them: the shore goes round a tee or
    green on the water side. Only the grown water is cut, so the kept shore is
    untouched. Needs shapely, as training_spline_layout.py does (Docs/TurfBoundaries.md). Returns the ring and the area
    cut (m2)."""
    try:
        from shapely.geometry import Point, Polygon
        from shapely.ops import unary_union
    except ImportError as error:
        raise RuntimeError('water_trace.py needs shapely: run it as training_spline_layout.py is run '
                           '(PYTHONPATH=Saved/TrainingSplinePython, Docs/TurfBoundaries.md)') from error
    from shapely.geometry import MultiPoint
    from shapely.ops import nearest_points
    old, new = Polygon(outline), Polygon(moved)
    grown = new.difference(old)
    dry = [Polygon(r['outline_m']).buffer(0).buffer(margin) for r in dry_regions(layout)]
    dry = [d for d in dry if d.intersects(grown)]
    if not dry:
        return moved, 0.0
    reach = grown.buffer(margin)

    def cut_out(pieces):
        kept = new.difference(unary_union(pieces).intersection(reach))
        return kept if kept.geom_type == 'Polygon' else max(kept.geoms, key=lambda g: g.area)

    kept = cut_out(dry)
    if kept.interiors:
        # A surface left as an island in the new water stays joined to the land behind it: the water between it and
        # the new shore beyond it is cut out with it.
        joined = []
        for piece in dry:
            if any(piece.intersects(Polygon(hole)) for hole in kept.interiors):
                shore = new.exterior
                points = list(piece.exterior.coords) + [nearest_points(shore, Point(p))[0].coords[0] for p in piece.exterior.coords]
                piece = MultiPoint(points).convex_hull.buffer(0)
            joined.append(piece)
        kept = cut_out(joined)
    ring = np.array(kept.exterior.coords)[:-1]
    # The ring keeps the outline's direction and, where it can, its first vertex.
    if (area(ring) > 0) != (area(moved) > 0):
        ring = ring[::-1]
    first = np.nonzero(np.all(ring == moved[0], axis=1))[0]
    if len(first):
        ring = np.roll(ring, -int(first[0]), 0)
    return ring, round(float(new.area - kept.area), 1)


def dry_area(layout, margin=DRY_MARGIN_M / 2):
    """The dry regions grown by margin, as one shapely geometry: what rounding a corner may not flood."""
    from shapely.geometry import Polygon
    from shapely.ops import unary_union
    return unary_union([Polygon(r['outline_m']).buffer(0).buffer(margin) for r in dry_regions(layout)])


def sharpest_moved_corner(outline, moved):
    """The sharpest turn (degrees) at any vertex of moved that is not one of outline's."""
    kept = {tuple(p) for p in outline}
    along, total = _along(moved)
    turns = [_turn(moved, along, total, i) for i, p in enumerate(moved) if tuple(p) not in kept]
    return max(turns, default=0.0)


def dry_clearance(moved, layout):
    """How far the water stays from each dry region within 10 m of it (m; negative inside)."""
    from shapely.geometry import Polygon
    water = Polygon(moved)
    out = []
    for region in dry_regions(layout):
        shape = Polygon(region['outline_m']).buffer(0)
        gap = shape.distance(water)
        if gap < 10:
            out.append({'region': region['id'], 'surface': region['surface'],
                        'clearance_m': round(-shape.intersection(water).area if gap == 0 else gap, 2)})
    return out


def newly_covered(outline, moved, layout):
    """Area (m2) of each course surface the moved water covers that the old did not, by surface and region."""
    low, high = moved.min(0), moved.max(0)
    xs = np.arange(low[0], high[0], COVER_STEP_M) + COVER_STEP_M / 2
    ys = np.arange(low[1], high[1], COVER_STEP_M) + COVER_STEP_M / 2
    grid = np.stack(np.meshgrid(xs, ys), -1).reshape(-1, 2)
    grown = grid[contains_many(moved, grid) & ~contains_many(outline, grid)]
    covered = []
    for region in layout['regions']:
        if region['surface'] not in COVER_SURFACES or not len(grown):
            continue
        ring = np.array(region['outline_m'], float)
        near = grown[np.all((grown >= ring.min(0)) & (grown <= ring.max(0)), axis=1)]
        hit = int(contains_many(ring, near).sum()) if len(near) else 0
        if hit:
            covered.append({'region': region['id'], 'surface': region['surface'], 'area_m2': round(hit * COVER_STEP_M ** 2, 1)})
    return covered


# ---- Moving the stretches -----------------------------------------------------------------------------------------

def stretch(outline_m, gap, seed):
    """The outline vertex indices (start, end, inclusive, walking forward) of the stretch round seed: from the vertex
    nearest the seed, out each way while the outline stands apart from the trace, to where it comes back within
    JOIN_M. None when the outline at the seed is already on the trace."""
    count = len(outline_m)
    centre = int(np.argmin(np.linalg.norm(outline_m - seed, axis=1)))
    # The seed marks the place; the stretch is the run of vertices apart from the trace nearest it.
    apart = gap > APART_M
    if not apart[centre]:
        order = np.argsort(np.linalg.norm(outline_m - seed, axis=1))
        candidates = [i for i in order[:max(count // 10, 1)] if apart[i]]
        if not candidates:
            return None
        centre = candidates[0]

    def walk(step):
        i, travelled = centre, 0
        while travelled < count:
            j = (i + step) % count
            if gap[j] <= JOIN_M:
                return j
            i, travelled = j, travelled + 1
        raise ValueError('The outline never comes back to the trace')

    return walk(-1), walk(1)


def _indices(start, end, count):
    out, i = [start], start
    while i != end:
        i = (i + 1) % count
        out.append(i)
    return out


def _trace_between(trace_m, a, b, along):
    """The trace from its closest point to a to its closest point to b, walking the trace the way along says (the
    direction the outline runs), as a polyline."""
    dense = resample(trace_m, 0.25)
    ia = int(np.argmin(np.linalg.norm(dense - a, axis=1)))
    ib = int(np.argmin(np.linalg.norm(dense - b, axis=1)))
    count = len(dense)
    forward = (ib - ia) % count
    backward = (ia - ib) % count
    # The outline and trace run the same way round when their areas have the same sign; otherwise walk back.
    step = 1 if along > 0 else -1
    span = forward if step > 0 else backward
    if span > count // 2:
        raise ValueError('The stretch would take more than half the trace; the trace and outline disagree there')
    return np.array([dense[(ia + step * k) % count] for k in range(span + 1)])


def contains(ring, point):
    x, y = point
    inside = False
    for (x1, y1), (x2, y2) in zip(ring, np.roll(ring, -1, 0)):
        if (y1 > y) != (y2 > y) and x < (x2 - x1) * (y - y1) / (y2 - y1) + x1:
            inside = not inside
    return inside


def refine_near(trace_m, outline_m, seed, inner=SEED_CLEAR_M, outer=None):
    """The trace laid on the outline round seed alone: a similarity fitted by trimmed ICP on the outline between inner
    and outer of the seed (the stretch itself left out), so a moved stretch joins the shore it sits in. Returns the
    trace and the median gap of that fit (m)."""
    outer = outer or LOCAL_REACH_M
    dense = resample(outline_m, 0.5)
    reach = np.linalg.norm(dense - seed, axis=1)
    target = dense[(reach > inner) & (reach < outer)]
    points = resample(trace_m, 1.0)
    reach = np.linalg.norm(points - seed, axis=1)
    points = points[(reach > inner) & (reach < outer)]
    if len(target) < 20 or len(points) < 20:
        return trace_m, float('nan')
    matrix = np.eye(3)
    for _ in range(30):
        mapped = apply(matrix, points)
        nearest = _nearest(mapped, target)
        gap = np.linalg.norm(mapped - nearest, axis=1)
        use = gap <= min(float(np.quantile(gap, 1 - TRIM)), MATCH_LIMIT_M)
        matrix = similarity(points[use], nearest[use])
    mapped = apply(matrix, points)
    _, gap, _ = closest_on(mapped, outline_m)
    return apply(matrix, trace_m), float(np.median(gap))


def move_stretches(outline_m, traces_m, seeds):
    """The outline with each seed's stretch replaced by its trace (one per seed, or one for all), eased in over EASE_M
    at both ends. Every other vertex is kept exactly. Returns the new outline and, per stretch, its report."""
    if isinstance(traces_m, np.ndarray):
        traces_m = [traces_m] * len(seeds)
    spans, gaps = [], []
    for seed, trace_m in zip(seeds, traces_m):
        _, gap, _ = closest_on(outline_m, trace_m)
        gaps.append(gap)
        spans.append(stretch(outline_m, gap, np.asarray(seed, float)))
    count = len(outline_m)
    replaced = {}
    reports = []
    done = []
    for seed, span, trace_m, gap in zip(seeds, spans, traces_m, gaps):
        if span is None:
            reports.append({'seed_m': [round(float(v), 2) for v in seed], 'moved': False})
            continue
        if span in done:
            # Two seeds in one stretch: it moves once.
            reports.append({'seed_m': [round(float(v), 2) for v in seed], 'moved': True, 'same_as_seed': done.index(span)})
            continue
        done.append(span)
        along = 1 if (area(outline_m) > 0) == (area(trace_m) > 0) else -1
        start, end = span
        a, b = outline_m[start], outline_m[end]
        piece = _trace_between(trace_m, a, b, along)
        piece = resample(piece, STEP_M, closed=False)
        # Ease the trace into the kept vertices: shift its ends onto them, fading over EASE_M.
        run = np.concatenate([[0.0], np.cumsum(np.linalg.norm(np.diff(piece, axis=0), axis=1))])
        total = run[-1]
        head = np.clip(1 - run / EASE_M, 0, 1)[:, None] * (a - piece[0])
        tail = np.clip(1 - (total - run) / EASE_M, 0, 1)[:, None] * (b - piece[-1])
        piece = piece + head + tail
        inner = piece[1:-1]
        span_indices = _indices(start, end, count)
        if any(i in replaced for i in span_indices):
            raise ValueError('Two stretches overlap; move their seeds apart')
        for i in span_indices[1:-1]:
            replaced[i] = None
        replaced[start] = ('start', inner)
        outside = sum(not contains(outline_m, p) for p in inner)
        reports.append({'seed_m': [round(float(v), 2) for v in seed], 'moved': True, 'vertices': [int(start), int(end)],
                        'replaced_vertices': len(span_indices) - 2, 'new_vertices': len(inner),
                        # Out: the water grows there; in: it shrinks.
                        'direction': 'out' if outside * 2 >= len(inner) else 'in',
                        'moved_max_m': round(float(gap[span_indices].max()), 2),
                        'moved_mean_m': round(float(gap[span_indices].mean()), 2),
                        'length_m': round(float(total), 1)})
    result = []
    for i in range(count):
        mark = replaced.get(i, 'keep')
        if mark == 'keep':
            result.append(outline_m[i])
        elif mark is not None:
            result.append(outline_m[i])
            result.extend(mark[1])
    return np.array(result), reports


# ---- Overlay ------------------------------------------------------------------------------------------------------

def draw_polyline(canvas, points, colour, closed=True, width=1):
    height, w, _ = canvas.shape
    pts = np.vstack([points, points[:1]]) if closed else points
    for p, q in zip(pts[:-1], pts[1:]):
        steps = int(max(abs(q - p).max() * 2, 1))
        for t in np.linspace(0, 1, steps + 1):
            x, y = p + (q - p) * t
            for dx in range(-(width // 2), width // 2 + 1):
                for dy in range(-(width // 2), width // 2 + 1):
                    xi, yi = int(round(x)) + dx, int(round(y)) + dy
                    if 0 <= xi < w and 0 <= yi < height:
                        canvas[yi, xi] = colour


def draw_cross(canvas, point, colour, size=5):
    x, y = point
    draw_polyline(canvas, np.array([[x - size, y], [x + size, y]]), colour, closed=False, width=1)
    draw_polyline(canvas, np.array([[x, y - size], [x, y + size]]), colour, closed=False, width=1)


# ---- Course -------------------------------------------------------------------------------------------------------

def course_layout(course):
    """The committed layout and corrections of a course (Assets/Data/CourseDesign/<Course>)."""
    import layout_snapshot
    site = layout_snapshot.site_folder(course)
    layout = json.loads((site / 'source_layout.json').read_text(encoding='utf-8'))
    corrections_path = site / 'corrections.json'
    corrections = json.loads(corrections_path.read_text(encoding='utf-8')) if corrections_path.is_file() else {}
    return layout, corrections, corrections_path


def default_image(course):
    import data_paths
    return data_paths.data_root() / 'references' / course / 'water_shape.png'


def to_metres(seeds, matrix):
    """Seeds given in layout metres, or in image pixels (kind 'px'), as layout metres."""
    return [apply(matrix, np.asarray([value], float))[0] if kind == 'px' else np.asarray(value, float) for kind, value in seeds]


def run(course, image_path, heading, seeds, lake_index=0, write=False, note='', anchor='bunkers'):
    """seeds: (kind, (x, y)) with kind 'm' (layout metres) or 'px' (image pixels). anchor: 'bunkers', or 'lake' to fit
    the trace on the outline itself."""
    layout, corrections, corrections_path = course_layout(course)
    lake = layout['water'][lake_index]
    outline = np.array(lake['outline_m'], float)
    image = read_png(image_path)
    trace_px, stroke = traced_line(image)
    start = initial_fit(trace_px, outline, heading)
    first, _ = fit(trace_px, outline, start, [])
    matrix, anchors = anchor_on_bunkers(image, layout, first) if anchor == 'bunkers' else (None, [])
    used = 'bunkers' if matrix is not None else 'lake'
    if used == 'bunkers':
        seeds_m = to_metres(seeds, matrix)
        trace_m = apply(matrix, trace_px)
        traces = [trace_m] * len(seeds_m)
        fit_ok = all(a['miss_m'] <= BUNKER_MISS_M for a in anchors)
    else:
        seeds_m = to_metres(seeds, first)
        matrix, gaps = fit(trace_px, outline, start, seeds_m)
        trace_m = apply(matrix, trace_px)
        local = [refine_near(trace_m, outline, seed) for seed in seeds_m]
        traces = [t for t, _ in local]
        fit_ok = float(np.median(gaps)) <= FIT_LIMIT_M and all(g <= FIT_LIMIT_M for _, g in local)
    _, gap, _ = closest_on(outline, trace_m)
    moved, stretches = move_stretches(outline, traces, seeds_m)
    moved, dry_cut = keep_dry(outline, moved, layout)
    kept_points = {tuple(p) for p in outline}
    moved, _, rounded = round_corners(moved, [tuple(p) not in kept_points for p in moved], dry_area(layout))
    sharpest = sharpest_moved_corner(outline, moved)
    from shapely.geometry import Polygon
    if not Polygon(moved).is_valid:
        raise RuntimeError('The moved outline crosses itself; see water_trace_overlay.png')
    kept = len({tuple(p) for p in outline} & {tuple(p) for p in moved})
    report = {
        'course': course, 'lake': lake['id'], 'image': str(image_path), 'heading_deg': heading,
        'anchor': used, 'anchor_bunkers': anchors, 'fit_ok': bool(fit_ok),
        'stroke_px': round(stroke, 2), 'scale_m_per_px': round(math.sqrt(abs(np.linalg.det(matrix[:2, :2]))), 4),
        'matrix_px_to_m': matrix.round(10).tolist(),
        'outline_to_trace_m': {'median': round(float(np.median(gap)), 2), 'p90': round(float(np.quantile(gap, 0.9)), 2)},
        'stretches': stretches,
        'vertices': {'before': len(outline), 'after': len(moved), 'kept': kept},
        'area_m2': {'before': round(abs(area(outline)), 1), 'after': round(abs(area(moved)), 1)},
        'kept_dry_m2': dry_cut, 'corners_rounded': rounded, 'sharpest_moved_corner_deg': round(sharpest, 1),
        'newly_covered': newly_covered(outline, moved, layout), 'dry_clearance_m': dry_clearance(moved, layout),
    }
    out = PROJECT / 'Saved' / 'CourseDesign' / course
    out.mkdir(parents=True, exist_ok=True)
    (out / 'water_trace_report.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    write_png(out / 'water_trace_overlay.png', overlay(image, matrix, outline, moved, trace_m, layout, anchors, seeds_m))
    if write:
        if not report['fit_ok']:
            raise RuntimeError('The fit is poor (see water_trace_report.json); not writing the corrections')
        water = corrections.setdefault('water', {})
        water[lake['id']] = {'outline_m': [[round(float(x), 3), round(float(y), 3)] for x, y in moved],
                             'reviewed': note or 'Stretches moved by the author onto the waterline traced over aerial imagery.'}
        corrections_path.write_text(json.dumps(corrections, indent=2) + '\n', encoding='utf-8', newline='\n')
    return report


def overlay(image, matrix, outline, moved, trace_m, layout, checks, seeds):
    """Two panels side by side: the outlines over the image, and over the layout (north up)."""
    left = image.copy()
    inverse = np.linalg.inv(matrix)
    to_px = lambda pts: apply(inverse, pts)
    for region in layout['regions']:
        pts = np.array(region['outline_m'], float)
        if region['surface'] in ('green', 'bunker'):
            draw_polyline(left, to_px(pts), (80, 200, 255), width=1)
    draw_polyline(left, to_px(outline), (255, 255, 255), width=1)
    draw_polyline(left, to_px(moved), (255, 230, 0), width=1)
    changed = _changed_points(outline, moved)
    for p in to_px(changed) if len(changed) else []:
        draw_cross(left, p, (255, 0, 255), 2)
    for check in checks:
        draw_cross(left, check['image_px'], (0, 255, 255), 6)
    for seed in seeds:
        draw_cross(left, to_px(np.array([seed]))[0], (255, 80, 0), 9)

    # The layout panel, north up, at the image's height.
    height = left.shape[0]
    pad = 30.0
    low = np.minimum(outline.min(0), moved.min(0)) - pad
    high = np.maximum(outline.max(0), moved.max(0)) + pad
    scale = (height - 1) / (high[1] - low[1])
    width = int((high[0] - low[0]) * scale) + 1
    right = np.full((height, width, 3), 32, np.uint8)
    panel = lambda pts: np.stack([(pts[:, 0] - low[0]) * scale, (high[1] - pts[:, 1]) * scale], axis=1)
    for region in layout['regions']:
        pts = np.array(region['outline_m'], float)
        colour = {'green': (60, 170, 60), 'bunker': (230, 220, 170), 'fairway': (40, 110, 40), 'tee': (90, 140, 90),
                  'fringe': (50, 140, 50)}.get(region['surface'], (90, 90, 90))
        draw_polyline(right, panel(pts), colour, width=1)
    draw_polyline(right, panel(trace_m), (200, 40, 40), width=1)
    draw_polyline(right, panel(outline), (255, 255, 255), width=1)
    draw_polyline(right, panel(moved), (255, 230, 0), width=2)
    for seed in seeds:
        draw_cross(right, panel(np.array([seed]))[0], (255, 80, 0), 9)
    return np.concatenate([left, np.full((height, 8, 3), 0, np.uint8), right], axis=1)


def _changed_points(outline, moved):
    keep = {tuple(p) for p in outline}
    return np.array([p for p in moved if tuple(p) not in keep]).reshape(-1, 2)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('course')
    parser.add_argument('--image', help='The screenshot with the red line; default <UOPENGOLF_DATA>/references/<Course>/water_shape.png')
    parser.add_argument('--heading', type=float, default=0.0, help="The view's heading, degrees clockwise from north")
    parser.add_argument('--seed', action='append', default=[], help='x,y layout metres of a stretch to move (repeat)')
    parser.add_argument('--seed-px', action='append', default=[], help='x,y image pixels of a stretch to move (repeat)')
    parser.add_argument('--lake', type=int, default=0, help='Index of the lake in the layout')
    parser.add_argument('--write', action='store_true', help="Write the outline into the course's corrections.json")
    parser.add_argument('--note', default='', help='The reviewed note written with the outline')
    parser.add_argument('--anchor', choices=('bunkers', 'lake'), default='bunkers',
                        help='Place the image by the course bunkers (default) or by the lake outline')
    args = parser.parse_args()
    seeds = [('m', tuple(float(v) for v in s.split(','))) for s in args.seed]
    seeds += [('px', tuple(float(v) for v in s.split(','))) for s in args.seed_px]
    if not seeds:
        parser.error('Name at least one stretch with --seed or --seed-px')
    report = run(args.course, Path(args.image) if args.image else default_image(args.course), args.heading, seeds,
                 args.lake, args.write, args.note, args.anchor)
    print(json.dumps({k: v for k, v in report.items() if k not in ('matrix_px_to_m', 'image')}, indent=2))


if __name__ == '__main__':
    main()
