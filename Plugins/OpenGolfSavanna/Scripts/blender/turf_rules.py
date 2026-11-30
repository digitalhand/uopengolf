# SPDX-License-Identifier: MIT
"""Original cut grass, with loose clumps and curved blades. Lengths are in metres."""
from dataclasses import dataclass
import math
import random


@dataclass(frozen=True)
class Turf:
    height: float
    width: float
    clump_spacing: float
    color: str
    clump_blades: tuple[int, int] = (4, 7)
    filler_fraction: float = 0.4
    segments: int = 2
    # Blades of three or more segments lean over towards the tip by up to this many radians (see _curved_rows).
    droop: float = 0.0
    height_range: tuple[float, float] = (.74, 1.25)
    lean_range: tuple[float, float] = (.35, .95)


# Short cuts are drawn only near the camera over matching ground, so fewer, wider, single-quad blades
# resolve better than dense sub-pixel ones. The green family is baked into a texture only.
SURFACES = {
    # The fairway bakes from the rough's base colour since it took the rough's style (2026-11-26).
    'Fairway': Turf(.015, .0040, .0132, '4F6525', (2, 4), 1.5, 1),
    'FirstCut': Turf(.030, .0038, .0166, '405E2D', (3, 5), 1.2),
    'Collar': Turf(.020, .0044, .0134, '52733A', (2, 4), 1.5, 1),
    'Green': Turf(.004, .0010, .0045, '638345', (3, 5), .25),
    # 50 mm rough after a hair-particle lawn: thin blades of even height, nearly upright at the root, leaning
    # over in their top third. Tiles are larger because the rough band is much wider than the cuts.
    'Rough': Turf(.050, .0034, .0150, '4F6525', (2, 3), 1.0, 3, droop=1.0, height_range=(.9, 1.1),
                  lean_range=(.08, .22)),
}

_SQUARES = (((.5, .5), '50cm'), ((.25, .25), '25cm'), ((.125, .125), '125mm'), ((.0625, .0625), '625mm'))
# Exported tiles per family: (size in metres, label). Tiled placement halves a tile at each level, so the
# squares must halve. Green is baked into a texture only.
FOOTPRINTS = {
    'Fairway': _SQUARES + (((.5, .05), 'Edge'),),
    'FirstCut': _SQUARES + (((.5, .05), 'Edge'),),
    'Collar': _SQUARES + (((.5, .05), 'Edge'),),
    'Rough': (((1, 1), '1m'), ((.5, .5), '50cm'), ((.25, .25), '25cm'), ((.125, .125), '125mm')),
}
# Feathered round patches for Foliage Mode painting: (nominal diameter in metres, label). They are kept apart from
# FOOTPRINTS, whose squares must halve for tiled placement. A round brush stroke with these leaves no square edges.
CIRCLES = {
    'Fairway': ((.40, 'Circle40cm'), (.20, 'Circle20cm'), (.10, 'Circle10cm')),
    'Rough': ((.60, 'Circle60cm'), (.30, 'Circle30cm'), (.15, 'Circle15cm')),
}
# Each patch variant has a lobed outline: at any angle its edge lies between (1 - PATCH_LOBE) and 1 of the radius,
# from a few random harmonics. The middle keeps tile density out to (1 - PATCH_FEATHER) of that edge. Over the feather
# band, a blade survives where a clump-scale value noise (PATCH_NOISE_CELL) beats its depth into the band, so the edge
# breaks up into clusters; where the noise is above 1 - PATCH_STRAY, clusters stray past the edge, never past the
# radius. A smooth radial falloff (2026-11-26, first sample) made the dense middle read as a taller tuft and left ring
# outlines where patches overlapped.
PATCH_LOBE = .22
PATCH_FEATHER = .3
PATCH_NOISE_CELL = .03
PATCH_STRAY = .12
# Roots sit this far below a round clump's pivot, like the square tiles' TileSinkM, so a clump never floats on uneven
# ground. Scattered and painted clumps get no other sink.
CIRCLE_SINK = {'Fairway': .0005, 'Rough': .003}


def _curved_rows(rng, spec, height, lean, direction, twist):
    """A blade that stands almost upright at the root and leans over towards the tip, like a hair strand with
    endpoint roughness. Returns rows of (along, z, span, angle), where along scales the horizontal reach also
    returned, so the caller places the rows exactly as it places straight blades."""
    segments = spec.segments
    curl = spec.droop * rng.uniform(.75, 1.25)
    tip_span = rng.uniform(.12, .3)
    start = math.atan2(lean, height)
    # Rows crowd towards the tip, where the blade bends.
    stations = [(i / segments) ** .8 for i in range(segments + 1)]
    points = [(0.0, 0.0)]
    for low, high in zip(stations, stations[1:]):
        angle = start + curl * ((low + high) / 2) ** 3
        reach, z = points[-1]
        points.append((reach + (high - low) * math.sin(angle), z + (high - low) * math.cos(angle)))
    scale = height / max(z for _, z in points)
    reach = points[-1][0] * scale
    spans = [.8] + [1 - .3 * (i - 1) / max(segments - 2, 1) for i in range(1, segments)] + [tip_span]
    rows = tuple((along * scale / reach if reach > 0 else 0, z * scale, span, direction + twist * station)
                 for (along, z), span, station in zip(points, spans, stations))
    return rows, reach


@dataclass(frozen=True)
class Blade:
    vertices: tuple
    tone: float
    patch: float


def blade_layout(surface, size, seed):
    """Place loose clumps plus scattered filler; tips can overlap neighbouring tiles."""
    spec = SURFACES[surface]
    if any(not math.isfinite(v) or v <= 0 for v in size):
        raise ValueError('A grass tile needs positive, finite dimensions')
    rng = random.Random(seed)
    phase = rng.uniform(0, math.tau)
    clumps = max(1, round(size[0]*size[1]/spec.clump_spacing**2))
    roots = []
    for _ in range(clumps):
        cx, cy = (rng.uniform(-s/2, s/2) for s in size)
        direction = rng.uniform(0, math.tau)
        patch = .5 + .25*math.sin(cx*29+phase)*math.cos(cy*19-phase)
        count = rng.randint(*spec.clump_blades)
        for _ in range(count):
            angle = rng.uniform(0, math.tau)
            radius = spec.clump_spacing * .42 * math.sqrt(rng.random())
            # Wrap clumps through the tile edge instead of trimming their tips into a straight wall.
            x = (cx + math.cos(angle)*radius + size[0]/2) % size[0] - size[0]/2
            y = (cy + math.sin(angle)*radius + size[1]/2) % size[1] - size[1]/2
            roots.append((x,y,direction+rng.uniform(-2.5,2.5),patch))
    for _ in range(round(len(roots)*spec.filler_fraction)):
        x, y = (rng.uniform(-s/2, s/2) for s in size)
        roots.append((x,y,rng.uniform(0,math.tau),rng.uniform(.3,.7)))
    for x,y,direction,patch in roots:
        yield _blade(rng,spec,x,y,direction,patch)


def _blade(rng,spec,x,y,direction,patch):
    # Random draws stay in this order: the maintained families' meshes are fingerprinted in the tests.
    height = spec.height * max(.7,min(1.3,rng.uniform(*spec.height_range)*(.9+.2*patch)))
    width = spec.width*rng.uniform(.65,1.4)
    lean = height*rng.uniform(*spec.lean_range)
    twist = rng.uniform(-.55,.55)
    vertices = []
    if spec.segments == 1:
        # One tapered quad: widest at the root.
        rows = ((0,0,1.0,direction),(1,height,rng.uniform(.25,.5),direction+twist))
    elif spec.segments == 2:
        middle = rng.uniform(.25,.5)
        rows = ((0,0,.65,direction),(middle,height*.53,1.0,direction+twist*.4),
                (1,height,rng.uniform(.45,.85),direction+twist))
    else:
        rows, lean = _curved_rows(rng, spec, height, lean, direction, twist)
    lx,ly = math.cos(direction)*lean,math.sin(direction)*lean
    for along,z,span,angle in rows:
        dx,dy = -math.sin(angle)*width*span/2,math.cos(angle)*width*span/2
        vertices.extend(((x+lx*along-dx,y+ly*along-dy,z),
                         (x+lx*along+dx,y+ly*along+dy,z)))
    return Blade(tuple(vertices),rng.uniform(.12,.95),patch)


class _PatchShape:
    """One patch variant's lobed outline and edge noise, drawn from the variant's own random stream."""

    def __init__(self, rng, radius):
        self.radius = radius
        self.harmonics = [(rng.uniform(.5, 1) / k, k, rng.uniform(0, math.tau)) for k in (2, 3, 4, 5)]
        samples = [self._lobes(i / 360 * math.tau) for i in range(360)]
        self.low, self.span = min(samples), (max(samples) - min(samples)) or 1.0
        self.cells = int(math.ceil(2 * radius / PATCH_NOISE_CELL)) + 1
        self.grid = [[rng.random() for _ in range(self.cells + 1)] for _ in range(self.cells + 1)]

    def _lobes(self, angle):
        return sum(amplitude * math.cos(k * angle + phase) for amplitude, k, phase in self.harmonics)

    def edge(self, angle):
        """The outline's distance from the centre at this angle, in metres."""
        return self.radius * (1 - PATCH_LOBE * (self._lobes(angle) - self.low) / self.span)

    def noise(self, x, y):
        """Smooth value noise in 0..1 at clump scale."""
        u = min(max((x + self.radius) / PATCH_NOISE_CELL, 0.0), self.cells - 1e-9)
        v = min(max((y + self.radius) / PATCH_NOISE_CELL, 0.0), self.cells - 1e-9)
        i, j = int(u), int(v)
        fx, fy = u - i, v - j
        fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
        top = self.grid[j][i] + (self.grid[j][i + 1] - self.grid[j][i]) * fx
        bottom = self.grid[j + 1][i] + (self.grid[j + 1][i + 1] - self.grid[j + 1][i]) * fx
        return top + (bottom - top) * fy

    def keeps(self, x, y, jitter):
        """Whether a root at (x, y) survives: always in the middle, by noise over the feathered edge, rarely beyond."""
        distance = math.hypot(x, y)
        if distance > self.radius:
            return False
        edge = self.edge(math.atan2(y, x))
        core = edge * (1 - PATCH_FEATHER)
        if distance <= core:
            return True
        level = self.noise(x, y)
        if distance >= edge:
            return level > 1 - PATCH_STRAY
        return .75 * level + .25 * jitter > (distance - core) / (edge - core)


def circle_layout(surface, diameter, seed):
    """A feathered round patch centred on the origin: loose clumps plus filler at tile density, inside a lobed
    outline whose edge breaks up into clusters (_PatchShape). Roots never pass the radius; tips can lean past it."""
    if surface not in CIRCLES:
        raise ValueError(f'No round clumps are made for {surface}; choose from {tuple(CIRCLES)}')
    if not math.isfinite(diameter) or diameter <= 0:
        raise ValueError('A round clump needs a positive, finite diameter')
    spec = SURFACES[surface]
    radius = diameter / 2
    rng = random.Random(seed)
    phase = rng.uniform(0, math.tau)
    shape = _PatchShape(rng, radius)

    def disc_point():
        r = radius * math.sqrt(rng.random())
        angle = rng.uniform(0, math.tau)
        return math.cos(angle) * r, math.sin(angle) * r

    roots = []
    planned = 0
    for _ in range(max(1, round(math.pi * radius ** 2 / spec.clump_spacing ** 2))):
        cx, cy = disc_point()
        direction = rng.uniform(0, math.tau)
        patch = .5 + .25*math.sin(cx*29+phase)*math.cos(cy*19-phase)
        count = rng.randint(*spec.clump_blades)
        planned += count
        if not shape.keeps(cx, cy, rng.random()):
            continue
        for _ in range(count):
            angle = rng.uniform(0, math.tau)
            offset = spec.clump_spacing * .42 * math.sqrt(rng.random())
            x, y = cx + math.cos(angle)*offset, cy + math.sin(angle)*offset
            if math.hypot(x, y) <= radius:
                roots.append((x, y, direction+rng.uniform(-2.5, 2.5), patch))
    # Filler follows the planned clump blades over the whole disc, so the middle is as dense as a tile.
    for _ in range(round(planned*spec.filler_fraction)):
        x, y = disc_point()
        if shape.keeps(x, y, rng.random()):
            roots.append((x, y, rng.uniform(0, math.tau), rng.uniform(.3, .7)))
    if not roots:
        roots.append((0.0, 0.0, rng.uniform(0, math.tau), .5))
    for x, y, direction, patch in roots:
        yield _blade(rng, spec, x, y, direction, patch)


def circle_mesh_name(family, label, number):
    """SM_TurfFairway_Circle40cm_01: Docs/ContentNaming.md, two-digit variants from 01."""
    return f'SM_Turf{family}_{label}_{number:02d}'


def blades(surface,size,seed):
    """Blade vertices for callers that do not need colour variation."""
    for blade in blade_layout(surface,size,seed):
        yield blade.vertices


def circle_blades(surface, diameter, seed):
    """Blade vertices of a round clump, before its sink."""
    for blade in circle_layout(surface, diameter, seed):
        yield blade.vertices


def mesh_data(surface,size,seed,shape='square'):
    """Return geometry, UVs and vertex colours; red stores height, green stores blade tone. A round clump takes
    size (diameter, diameter) and sinks its roots by CIRCLE_SINK; its colours and UVs are those of the unsunk blades."""
    if shape == 'square':
        layout, sink = blade_layout(surface,size,seed), 0.0
    elif shape == 'circle':
        if len(size) != 2 or size[0] != size[1]:
            raise ValueError('A round clump takes its size as (diameter, diameter)')
        if surface not in CIRCLE_SINK:
            raise ValueError(f'No round clumps are made for {surface}; choose from {tuple(CIRCLES)}')
        layout, sink = circle_layout(surface,size[0],seed), CIRCLE_SINK[surface]
    else:
        raise ValueError(f'Unknown turf shape {shape!r}')
    vertices,faces,uvs,colors = [],[],[],[]
    for blade in layout:
        start = len(vertices)
        vertices.extend(blade.vertices)
        tip = max(v[2] for v in blade.vertices)
        for row in range(len(blade.vertices)//2-1):
            a = start+2*row
            faces.append((a,a+1,a+3,a+2))
        uvs.extend((side,v[2]/tip) for i,v in enumerate(blade.vertices) for side in (i%2,) )
        colors.extend((v[2],blade.tone,blade.patch,1) for v in blade.vertices)
    maximum = max(v[2] for v in vertices)
    colors = [(r/maximum,g,b,a) for r,g,b,a in colors]
    if sink:
        vertices = [(x,y,z-sink) for x,y,z in vertices]
    return vertices,faces,uvs,colors
