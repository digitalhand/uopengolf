# SPDX-License-Identifier: MIT
"""Bake the course surface field: signed distances to the play outlines for the turf shader.

Each RGBA channel holds one surface's signed distance in metres (negative inside), clamped to
its range and stored as 0.5 + d / (2 * range). Bilinear filtering of a distance field keeps
straight and curved edges smooth between texels. The ground and blade materials read the same
field, so a seam between two ground materials shows no change of colour. A JSON sidecar
carries the bounds and ranges, so Unreal's Python never needs NumPy.

A spec's "cuts" are outlines that take their ground back from a channel: a rough drawn over a fairway.
"""
import argparse
import json
from pathlib import Path
import struct

import numpy as np

# Channel order and range in metres. Fairway's 2.5 m once reached across the first-cut band (removed 2026-11-23);
# it is kept so the baked field stays valid.
CHANNELS = (('FAIRWAY', 2.5), ('GREEN', 1.5), ('FRINGE', 1.5), ('SAND', 1.5))
# Later surfaces are drawn over earlier ones, matching the terrain's last-region-wins rule.
LAYER_ORDER = ('ROUGH', 'FAIRWAY', 'FRINGE', 'GREEN', 'SAND')
SIZE = (4096, 1024)
# Texels per side of the blocks that measure only their nearby outline segments.
TILE = 64


def polygon_fields(points, x, y):
    inside = np.zeros(np.broadcast_shapes(x.shape, y.shape), dtype=bool)
    distance = np.full(inside.shape, np.inf)
    for a, b in zip(points, points[1:] + points[:1]):
        dx, dy = b[0]-a[0], b[1]-a[1]
        t = np.clip(((x-a[0])*dx + (y-a[1])*dy) / max(dx*dx+dy*dy, 1e-12), 0, 1)
        distance = np.minimum(distance, np.hypot(x-a[0]-t*dx, y-a[1]-t*dy))
        if abs(dy) > 1e-12:
            inside ^= ((a[1] > y) != (b[1] > y)) & (x < dx*(y-a[1])/dy+a[0])
    return inside | (distance < 1e-5), distance


def check_layer_order(spec):
    ranks = [LAYER_ORDER.index(r['surface']) for r in spec['regions'] if r['surface'] in LAYER_ORDER]
    if ranks != sorted(ranks):
        raise ValueError('Regions must run rough, fairway, fringe, green, sand so the shader layers match play')


def field_bounds(spec, margin=8.0):
    """Every non-rough outline plus a margin, in terrain metres: ((min x, min y), (max x, max y))."""
    points = [p for r in spec['regions'] if r['surface'] != 'ROUGH' for p in r['outline']]
    if not points:
        raise ValueError('The course needs at least one play outline')
    low = tuple(float(min(p[i] for p in points) - margin) for i in range(2))
    high = tuple(float(max(p[i] for p in points) + margin) for i in range(2))
    return low, high


def _segment_boxes(points, limit):
    """Outline segments (point i to point i + 1, closing on the first) and their bounding boxes grown by limit."""
    a = np.asarray(points, dtype=float)
    b = np.roll(a, -1, axis=0)
    return a, b, np.minimum(a, b) - limit, np.maximum(a, b) + limit


def _reaching(low, high, box):
    (x0, y0), (x1, y1) = box
    return np.flatnonzero((low[:, 0] <= x1) & (high[:, 0] >= x0) & (low[:, 1] <= y1) & (high[:, 1] >= y0))


def nearby_segments(points, box, limit):
    """Indices of the outline segments whose bounding box, grown by limit, reaches a box of texel centres
    ((min x, min y), (max x, max y)). Every segment within limit of a texel in the box is among them."""
    return _reaching(*_segment_boxes(points, limit)[2:], box)


def _segment_distance(a, b, x, y):
    """Distance from texel centres (x a row, y a column) to the nearest of the segments a to b, as polygon_fields."""
    nearest = np.full(np.broadcast_shapes(x.shape, y.shape), np.inf)
    for start in range(0, len(a), 128):  # Bounds the (segments, rows, columns) temporaries.
        ax, ay = a[start:start + 128, 0, None, None], a[start:start + 128, 1, None, None]
        dx, dy = b[start:start + 128, 0, None, None] - ax, b[start:start + 128, 1, None, None] - ay
        t = np.clip(((x-ax)*dx + (y-ay)*dy) / np.maximum(dx*dx+dy*dy, 1e-12), 0, 1)
        nearest = np.minimum(nearest, np.hypot(x-ax-t*dx, y-ay-t*dy).min(axis=0))
    return nearest


def _inside_rows(a, b, x, y):
    """Even-odd inside test of one outline, as polygon_fields: for each row, count the crossings right of each texel."""
    ok = np.abs(b[:, 1] - a[:, 1]) > 1e-12
    a, b = a[ok], b[ok]
    dx, dy = b[:, 0] - a[:, 0], b[:, 1] - a[:, 1]
    crosses = (a[:, 1] > y) != (b[:, 1] > y)
    cross_x = dx*(y-a[:, 1])/dy+a[:, 0]
    inside = np.zeros((y.shape[0], x.shape[0]), dtype=bool)
    for row in range(y.shape[0]):
        crossings = np.sort(cross_x[row][crosses[row]])
        inside[row] = (len(crossings) - np.searchsorted(crossings, x, side='right')) % 2 == 1
    return inside


def _measure(signed, points, xs, y, limit):
    """Lower one channel's signed distances over a band of rows by one outline. Texels farther than limit from it are
    left alone: past the limit every distance clamps to the same texel value, inside or out."""
    a, b, low, high = _segment_boxes(points, limit)
    (left, top), (right, bottom) = low.min(axis=0), high.max(axis=0)
    columns = np.flatnonzero((xs >= left) & (xs <= right))
    if y[-1, 0] < top or y[0, 0] > bottom or not columns.size:
        return
    first, last = columns[0], columns[-1] + 1
    inside = _inside_rows(a, b, xs[first:last], y)
    distance = np.full(inside.shape, np.inf)
    for start in range(first, last, TILE):
        end = min(last, start + TILE)
        near = _reaching(low, high, ((xs[start], y[0, 0]), (xs[end - 1], y[-1, 0])))
        if near.size:
            distance[:, start-first:end-first] = _segment_distance(a[near], b[near], xs[None, start:end], y)
    inside |= distance < 1e-5
    window = signed[:, first:last]
    np.minimum(window, np.where(inside, -distance, distance), out=window)


def field_channels(spec, bounds, width=SIZE[0], height=SIZE[1]):
    """RGBA8 rows, top row at the minimum y. Each block of TILE x TILE texels measures only the segments within its
    channel's range, so a course-sized field bakes in seconds; the result matches measuring every segment."""
    check_layer_order(spec)
    (x0, y0), (x1, y1) = bounds
    xs = x0 + (np.arange(width) + 0.5) * (x1 - x0) / width
    ys = y0 + (np.arange(height) + 0.5) * (y1 - y0) / height
    limits = dict(CHANNELS)
    result = np.empty((height, width, 4), dtype=np.uint8)
    for start in range(0, height, TILE):
        y = ys[start:start + TILE, None]
        signed = {surface: np.full((y.shape[0], width), np.inf) for surface in limits}
        for region in spec['regions']:
            if region['surface'] in limits:
                _measure(signed[region['surface']], region['outline'], xs, y, limits[region['surface']])
        for cut in spec.get('cuts', ()):
            taken = np.full((y.shape[0], width), np.inf)
            _measure(taken, cut['outline'], xs, y, limits[cut['surface']])
            np.maximum(signed[cut['surface']], -taken, out=signed[cut['surface']])
        for channel, (surface, limit) in enumerate(CHANNELS):
            result[start:start + TILE, :, channel] = np.rint(np.clip(.5 + signed[surface] / (2 * limit), 0, 1) * 255).astype(np.uint8)
    return result


def decode(texel):
    """Distances in metres from one RGBA texel."""
    return {surface: (int(texel[i]) / 255 - .5) * 2 * limit for i, (surface, limit) in enumerate(CHANNELS)}


def write_field(spec, output, width=SIZE[0], height=SIZE[1]):
    """Write a 32-bit top-left Targa and its JSON sidecar; returns the sidecar contents."""
    bounds = field_bounds(spec)
    data = field_channels(spec, bounds, width, height)
    header = struct.pack('<BBBHHBHHHHBB', 0, 0, 2, 0, 0, 0, 0, 0, width, height, 32, 0x28)
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_bytes(header + data[:, :, [2, 1, 0, 3]].tobytes())
    info = {'minimum': list(bounds[0]), 'maximum': list(bounds[1]), 'size': [width, height],
            'channels': [[surface, limit] for surface, limit in CHANNELS]}
    output.with_suffix('.json').write_text(json.dumps(info, indent=2) + '\n')
    return info


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('definition', type=Path, help='Course outlines exported by ApplyCutTurf.py --export-mask')
    parser.add_argument('output', type=Path, help='Targa to write, for example T_CourseSurfaceField.tga')
    # Training's 4096 x 1024 field has 10 x 6.4 cm texels. A full course needs about 27 cm texels at 4096 x 4096
    # (Docs/CourseDesign/course_turf_hunter_ranch.md).
    parser.add_argument('--size', type=int, nargs=2, default=SIZE, metavar=('WIDTH', 'HEIGHT'))
    args = parser.parse_args(argv)
    write_field(json.loads(args.definition.read_text()), args.output, *args.size)


if __name__ == '__main__':
    main()
