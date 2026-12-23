# SPDX-License-Identifier: MIT
"""The rough-to-desert ground mask of a course on the savanna ground (BuildSavannaGround.course_mask).

Terrain-local metres; no unreal import, so the rules run under plain Python tests.
"""
import math

# The rough is solid out to ROUGH_SOLID_M from play, where the 12 m band of 3D grass tiles ends,
# then fades to desert over ROUGH_FADE_M, so no wide strip of bare rough shows past the tiles.
ROUGH_SOLID_M = 12.0
ROUGH_FADE_M = 4.0
# A course's mask texel, so the fade spans three texels and the rough's edge follows play smoothly. At Training's
# 1024 x 512 over 2.3 km a texel was 2.2 x 4.7 m, wider than the fade, and the edge showed every texel as a step.
COURSE_MASK_TEXEL_M = 1.25


def _inside(outline, x, y):
    inside = False
    for (ax, ay), (bx, by) in zip(outline, outline[1:] + outline[:1]):
        if (ay > y) != (by > y) and x < ax + (y - ay) * (bx - ax) / (by - ay):
            inside = not inside
    return inside


def mask_size(minimum, maximum, texel_m=COURSE_MASK_TEXEL_M, largest=4096):
    """The smallest power-of-two width and height, at least 64, whose texels span at most texel_m of the bounds; never
    more than largest a side."""
    def side(length):
        size = 64
        while size < largest and length / size > texel_m:
            size *= 2
        return size
    return side(maximum[0] - minimum[0]), side(maximum[1] - minimum[1])


def ground_mask(outlines, minimum, maximum, width=1024, height=512, fills=()):
    """White near play, black beyond ROUGH_SOLID_M + ROUGH_FADE_M. Texture row zero corresponds to minimum Y.

    fills are outlines that are rough all through, however far from play: a course's mapped rough.
    """
    reach = ROUGH_SOLID_M + ROUGH_FADE_M
    pixels = bytearray(width * height)
    sx = (maximum[0] - minimum[0]) / width
    sy = (maximum[1] - minimum[1]) / height
    for outline in fills:
        x0 = max(0, int(math.floor((min(p[0] for p in outline) - minimum[0]) / sx)))
        x1 = min(width, int(math.ceil((max(p[0] for p in outline) - minimum[0]) / sx)))
        y0 = max(0, int(math.floor((min(p[1] for p in outline) - minimum[1]) / sy)))
        y1 = min(height, int(math.ceil((max(p[1] for p in outline) - minimum[1]) / sy)))
        for row in range(y0, y1):
            y = minimum[1] + (row + 0.5) * sy
            for col in range(x0, x1):
                if _inside(outline, minimum[0] + (col + 0.5) * sx, y):
                    pixels[row * width + col] = 255
    for outline in outlines:
        for a, b in zip(outline, outline[1:] + outline[:1]):
            dx, dy = b[0] - a[0], b[1] - a[1]
            length2 = dx * dx + dy * dy
            x0 = max(0, int(math.floor((min(a[0], b[0]) - reach - minimum[0]) / sx)))
            x1 = min(width, int(math.ceil((max(a[0], b[0]) + reach - minimum[0]) / sx)))
            y0 = max(0, int(math.floor((min(a[1], b[1]) - reach - minimum[1]) / sy)))
            y1 = min(height, int(math.ceil((max(a[1], b[1]) + reach - minimum[1]) / sy)))
            for row in range(y0, y1):
                py = minimum[1] + (row + 0.5) * sy - a[1]
                for col in range(x0, x1):
                    px = minimum[0] + (col + 0.5) * sx - a[0]
                    t = max(0, min(1, (px * dx + py * dy) / length2)) if length2 else 0
                    distance = math.hypot(px - t * dx, py - t * dy)
                    fade = max(0, min(1, (distance - ROUGH_SOLID_M) / ROUGH_FADE_M))
                    value = round(255 * (1 - fade * fade * (3 - 2 * fade)))
                    index = row * width + col
                    pixels[index] = max(pixels[index], value)
    return bytes(pixels)


def mask_shortfall(mask, outlines, minimum, maximum, width=1024, height=512):
    """Outline points where a ground mask is not solid rough, in outline order.

    Every play edge is solid rough in a mask made from the current outlines. A mask baked from an older layout leaves
    desert under the rough tiles where play has moved, and the gaps between the square tiles and a curved edge show it.
    Points outside the mask's bounds count as uncovered.
    """
    sx = (maximum[0] - minimum[0]) / width
    sy = (maximum[1] - minimum[1]) / height
    uncovered = []
    for outline in outlines:
        for x, y in outline:
            col = math.floor((x - minimum[0]) / sx)
            row = math.floor((y - minimum[1]) / sy)
            inside = 0 <= col < width and 0 <= row < height
            if not inside or mask[row * width + col] < 255:
                uncovered.append((x, y))
    return uncovered
