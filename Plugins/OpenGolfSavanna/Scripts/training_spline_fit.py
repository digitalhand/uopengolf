# SPDX-License-Identifier: MIT
"""Fit editable cubic segments to a densely sampled closed Training outline, in metres."""
import math


def fit_ring(points, tolerance=0.06):
    """Return (position, arrive tangent, leave tangent) at each handle for Unreal cubic Hermite curves."""
    count = len(points)
    tangents = []
    for i in range(count):
        before, after = points[i - 1], points[(i + 1) % count]
        length = math.dist(before, after)
        tangents.append(tuple((b - a) / max(length, 1e-9) for a, b in zip(before, after)))
    segments = []

    def fit(start, end):
        a, b = points[start], points[end % count]
        ta, tb = tangents[start], tangents[end % count]
        distances = [0.]
        for j in range(start, end):
            distances.append(distances[-1] + math.dist(points[j], points[(j + 1) % count]))
        length = distances[-1]
        # Match endpoint directions. Subdivide until the fitted cubic reproduces the dense contour.
        worst, split = 0., None
        for j in range(start + 1, end):
            t = distances[j - start] / length
            h = t*t*(3 - 2*t)
            pos = tuple((1-h)*x + h*y + length*(t*(1-t)**2*u - t*t*(1-t)*v)
                        for x, y, u, v in zip(a, b, ta, tb))
            error = math.dist(pos, points[j])
            if error > worst:
                worst, split = error, j
        if worst > tolerance:
            fit(start, split)
            fit(split, end)
        else:
            segments.append((start, length))

    quarters = [count * i // 4 for i in range(5)]
    for start, end in zip(quarters, quarters[1:]):
        fit(start, end)
    return [(points[j], tuple(v * segments[i-1][1] for v in tangents[j]), tuple(v * length for v in tangents[j]))
            for i, (j, length) in enumerate(segments)]
