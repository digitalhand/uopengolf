# SPDX-License-Identifier: MIT
"""Worn, sandy patches and olive grass on a practice tee, as on a real range where every ball is hit from one line.

Pure Python: the Custom-node HLSL that ApplyCourseTurf.py lays over a copy of the shared turf material, and the same
pattern in numpy (sand_cover) for the tests and offline previews.

Everything is measured in terrain metres (+X down the range, +Y right of it, 0,0 at the ball spot). The pattern is
value noise at three sizes, stretched along the hitting line, cut at a threshold that rises with distance from the
line: about a third of the ground is sand there, thinning to scattered scrapes at the front and back of the tee.
The grass between is a blend: pale thin turf, mostly beside the sand, darker lush patches away from it, and fine flecks
of both.
"""
import math

# Linear albedos, calibrated on captures of UOpenGolf.Visual.TrainingRange against the owner's photo of a real practice
# tee (2026-12-24): its grass renders at hue 72 degrees with linear R/G 0.79 and B/G 0.22, its sand near #B39C7C.
GRASS = (.096, .137, .045)
PALE = (.245, .293, .178)  # The palest thin turf and flecks; the photo's render near #939865.
DARK = (.051, .077, .016)  # The darkest patches and flecks; the photo's render near #46511C.
SAND = (.327, .258, .172)
# Ground scans laid over the tones above. Each covers a metre or more, so its blades and clods are larger than a pixel from
# standing height, where the turf's own 50 cm bake averages out to flat green. size_m is the ground one repeat covers;
# even and chroma are PrepareTeeScans.ratio's; gain stretches the scan's contrast; turn is in degrees.
SCANS = {
    'TeeTurf': {'source': 'ambientCG', 'asset': 'Grass004', 'size_m': 1.4, 'even': .8, 'chroma': .6, 'gain': 1.0, 'turn': 0},
    'TeeThinTurf': {'source': 'Poly Haven', 'asset': 'withered_grass', 'size_m': 2.0, 'even': .5, 'chroma': .5, 'gain': 1.0,
                    'turn': 31},
    'TeeBare': {'source': 'Poly Haven', 'asset': 'farm_soil', 'size_m': 2.0, 'even': .5, 'chroma': .4, 'gain': 1.0,
                'turn': -23},
}
SCAN_FOLDER = 'Saved/AssetImport/TeeWear'
RELIEF_SCANS = ('TeeTurf', 'TeeBare')   # The thin turf lies on the turf's own relief, which saves a texture.
SCAN_MEAN = .25       # Linear value of a prepared scan's mean; four times it still fits the texture.
RELIEF = .8           # Strength of the scans' normal maps.

LINE_X_M = 1.0        # The hitting line's middle: divots start at the ball and run forward.
LINE_WIDTH_M = 4.5    # Distance at which the wear has fallen to 1/e.
# Noise octaves: cell size (metres down the range, along the line), weight, seed and turn in degrees. Each is turned
# differently, so no patch shows the noise's square cells.
OCTAVES = (((1.3, 2.6), .52, 14, 9), ((.45, .8), .28, 2, -17), ((.13, .18), .20, 3, 33))
# The noise value above which ground is bare, on the hitting line and far from it (test_tee_wear.py checks the shares).
LINE_THRESHOLD = .52
FAR_THRESHOLD = .72
EDGE = .020           # Softness of a patch's edge, in noise value.
EDGE_HEIGHT = .20     # Noise value by which a clod's top beats a hollow between blades, so patches fray along the scans.
HOLLOW, HOLLOW_SHADE = .30, .60   # Bare ground lower than this height rank darkens, down to this share of its colour.
RIM_SHADE = .80       # The turf's lip shades the bare ground beside it.
FRINGE = .16          # The pale, thin turf beside a patch fades out over this much noise value.
FRINGE_PALE = .30     # How pale the turf is right at the sand's edge.
# Soft patches of the blend, as OCTAVES. High values are pale, low ones dark; the scans supply everything finer.
BLEND_OCTAVES = (((1.2, 1.9), .50, 6, 21), ((.38, .55), .32, 7, -28), ((.09, .12), .18, 10, 12))
BLEND_START, BLEND_END = .53, .82
PALE_PATCH, DARK_PATCH = .32, .65   # Strongest share of PALE and DARK in a patch.
SAND_PULL = .16       # Beside sand the blend leans this much towards pale.


def _turn(degrees):
    return math.cos(math.radians(degrees)), math.sin(math.radians(degrees))


def noise_hlsl():
    """A struct with seam-free value noise in 0..1, the hash of BuildTerrainAssets.value_noise."""
    return '''struct FWear { float Noise(float2 q,int s,float footprint)
{
    float2 i=floor(q), f=frac(q); f=f*f*(3-2*f);
    int2 c=int2(i)+32768+7919*s;
    uint4 h=uint4(c.x,c.x+1,c.x,c.x+1)*73856093u^uint4(c.y,c.y,c.y+1,c.y+1)*19349663u;
    h=(h^61u)^(h>>16); h*=9u; h^=h>>4; h*=0x27d4eb2du; h^=h>>15;
    float4 v=float4(h>>8)/16777215.0;
    // Cells smaller than a pixel settle on their mean instead of sparkling.
    return lerp(lerp(lerp(v.x,v.y,f.x),lerp(v.z,v.w,f.x),f.y),0.5,smoothstep(0.3,1.0,footprint));
} } W;
'''


def mask_hlsl():
    """float4(bareness, pale, dark, inside the tee): bareness is above zero where the ground is bare, before the scans'
    heights. Inputs: P world cm, O FieldOriginCm, F FieldForward, Box (centre, half) m."""
    def octave(total, cell, weight, seed, degrees):
        c, s = _turn(degrees)
        return (f'{total}+={weight}*W.Noise(float2({c:.6f}*L.x+{-s:.6f}*L.y,{s:.6f}*L.x+{c:.6f}*L.y)/float2({cell[0]},{cell[1]}),'
                f'{seed},px/{min(cell)});')
    octaves, blend = ('\n'.join(octave(total, *values) for values in group)
                      for total, group in (('n', OCTAVES), ('m', BLEND_OCTAVES)))
    return noise_hlsl() + f'''float2 q=(P.xy-O.xy)/100.0; float2 L=float2(dot(q,F.xy),dot(q,float2(-F.y,F.x)));
float2 b=abs(L-Box.xy)-Box.zw;
if (max(b.x,b.y)>0) return float4(-1,0,0,0);
// The mean of the pixel's long and short side on the ground: its long side alone smears low views into streaks.
float px=sqrt(max(length(ddx(q))*length(ddy(q)),1e-8));
float n=0;
{octaves}
float d=(L.x-({LINE_X_M}))/{LINE_WIDTH_M};
float e=n-lerp({FAR_THRESHOLD},{LINE_THRESHOLD},exp(-d*d));
float beside=smoothstep(-{FRINGE},0.0,e);
float m={SAND_PULL}*beside;
{blend}
float pale={PALE_PATCH}*smoothstep({BLEND_START},{BLEND_END},m)+{FRINGE_PALE}*beside*beside;
float dark={DARK_PATCH}*smoothstep({BLEND_START},{BLEND_END},1-m);
return float4(e,saturate(pale),saturate(dark),1);'''


def uv_hlsl(scan):
    """Texture repeats of a scan at world cm P, turned so no two scans line up."""
    c, s = _turn(scan['turn'])
    return f"return float2({c:.6f}*P.x+{-s:.6f}*P.y,{s:.6f}*P.x+{c:.6f}*P.y)/{scan['size_m'] * 100:.1f};"


# M is the mask; G, K and B are the turf, thin turf and bare scans with their height rank in alpha. Pale tops and dark
# hollows follow the turf's own blades. Heights average one half, so patches keep the share the mask gives them.
BLEND_HLSL = f'''float e=M.x+{EDGE_HEIGHT}*(B.a-G.a);
float soft={EDGE}+0.5*fwidth(e);
return float4(smoothstep(-soft,soft,e),saturate(M.y*(0.4+1.2*K.a)),saturate(M.z*(1.5-G.a)),M.w);'''

# C is the turf's own colour, whose tee tone T is replaced by the blend's, so its soft patches and close-up blades stay.
COLOR_HLSL = f'''float3 g=max(1+(G.rgb/{SCAN_MEAN}-1)*{SCANS['TeeTurf']['gain']},0);
float3 k=max(1+(K.rgb/{SCAN_MEAN}-1)*{SCANS['TeeThinTurf']['gain']},0);
float3 grass=C/max(T,0.001)*lerp(lerp(Grass,Pale,W.y),Dark,W.z)*lerp(g,k,saturate(2*W.y));
float3 bare=Sand*max(1+(B.rgb/{SCAN_MEAN}-1)*{SCANS['TeeBare']['gain']},0);
bare*=lerp({HOLLOW_SHADE},1.0,smoothstep(0.0,{HOLLOW},B.a))*lerp({RIM_SHADE},1.0,smoothstep(0.0,0.06,M.x));
return lerp(C,lerp(grass,bare,W.x),W.w);'''


def normal_hlsl():
    """The scans' relief over the ground's slope, turned back from each scan's own axes; it fades out with distance."""
    c, s = _turn(SCANS['TeeBare']['turn'])
    return f'''float f=1-smoothstep(800.0,3000.0,D);
float2 bare=float2({c:.6f}*BN.x+{s:.6f}*BN.y,{-s:.6f}*BN.x+{c:.6f}*BN.y);
float3 g=normalize(G); float3 p=float3(lerp(GN.xy,bare,W.x)*Strength*f,0);
return normalize(lerp(N,normalize(lerp(N,g,W.x)+p-g*dot(g,p)),W.w));'''


ROUGHNESS_HLSL = 'return lerp(R,0.95,W.x*W.w);'


def box(outline, margin=.5):
    """(centre x, centre y, half x, half y) in terrain metres round an outline: the only ground that is worn."""
    xs, ys = zip(*outline)
    return ((min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2,
            (max(xs) - min(xs)) / 2 + margin, (max(ys) - min(ys)) / 2 + margin)


def value_noise(np, x, y, seed):
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    offset = 32768 + 7919 * seed

    def corner(dx, dy):
        cx, cy = ((v.astype(np.int64) + offset + d).astype(np.uint32) for v, d in ((ix, dx), (iy, dy)))
        h = cx * np.uint32(73856093) ^ cy * np.uint32(19349663)
        h = (h ^ np.uint32(61)) ^ (h >> np.uint32(16))
        h = h * np.uint32(9)
        h ^= h >> np.uint32(4)
        h = h * np.uint32(0x27d4eb2d)
        h ^= h >> np.uint32(15)
        return (h >> np.uint32(8)) / 16777215.0
    top = corner(0, 0) * (1 - fx) + corner(1, 0) * fx
    low = corner(0, 1) * (1 - fx) + corner(1, 1) * fx
    return top * (1 - fy) + low * fy


def _smoothstep(np, low, high, value):
    t = np.clip((value - low) / (high - low), 0, 1)
    return t * t * (3 - 2 * t)


def mask(x, y, tee_box):
    """The shader's bareness, pale, dark and inside at terrain metres x, y (numpy arrays), close up."""
    import numpy as np
    x, y = np.asarray(x, float), np.asarray(y, float)

    def total(octaves):
        n = 0
        for (cx, cy), weight, seed, degrees in octaves:
            c, s = _turn(degrees)
            n = n + weight * value_noise(np, (c * x - s * y) / cx, (s * x + c * y) / cy, seed)
        return n
    line = np.exp(-((x - LINE_X_M) / LINE_WIDTH_M) ** 2)
    e = total(OCTAVES) - (FAR_THRESHOLD + (LINE_THRESHOLD - FAR_THRESHOLD) * line)
    inside = (abs(x - tee_box[0]) <= tee_box[2]) & (abs(y - tee_box[1]) <= tee_box[3])
    beside = _smoothstep(np, -FRINGE, 0, e)
    m = SAND_PULL * beside + total(BLEND_OCTAVES)
    pale = PALE_PATCH * _smoothstep(np, BLEND_START, BLEND_END, m) + FRINGE_PALE * beside ** 2
    dark = DARK_PATCH * _smoothstep(np, BLEND_START, BLEND_END, 1 - m)
    return np.where(inside, e, -1), np.clip(pale, 0, 1) * inside, np.clip(dark, 0, 1) * inside, inside


def cover(x, y, tee_box, turf=.5, thin=.5, bare=.5):
    """BLEND_HLSL's sand, pale and dark weights for the scans' height ranks; one half is a distant pixel's mean."""
    import numpy as np
    e, pale, dark, inside = mask(x, y, tee_box)
    return (_smoothstep(np, -EDGE, EDGE, e + EDGE_HEIGHT * (bare - turf)) * inside,
            np.clip(pale * (.4 + 1.2 * thin), 0, 1), np.clip(dark * (1.5 - turf), 0, 1))


def sand_cover(x, y, tee_box, **heights):
    return cover(x, y, tee_box, **heights)[0]


def grass_albedo(pale, dark):
    """The blend's linear albedo for its pale and dark weights, as COLOR_HLSL mixes it."""
    import numpy as np
    pale, dark = pale[..., None], dark[..., None]
    return (np.array(GRASS) * (1 - pale) + np.array(PALE) * pale) * (1 - dark) + np.array(DARK) * dark


def albedo(x, y, tee_box, scans):
    """COLOR_HLSL close up at terrain metres x, y, without the shared turf's own patches. scans: name -> its RGBA there,
    linear colour and height rank (numpy arrays)."""
    import numpy as np
    heights = [scans[name][..., 3] for name in SCANS]
    e = mask(x, y, tee_box)[0]
    sand, pale, dark = cover(x, y, tee_box, *heights)
    turf, thin, bare = (np.maximum(1 + (scans[name][..., :3] / SCAN_MEAN - 1) * scan['gain'], 0) for name, scan in SCANS.items())
    mixed = np.clip(2 * pale, 0, 1)[..., None]
    grass = grass_albedo(pale, dark) * (turf * (1 - mixed) + thin * mixed)
    shade = ((HOLLOW_SHADE + (1 - HOLLOW_SHADE) * _smoothstep(np, 0, HOLLOW, heights[2])) *
             (RIM_SHADE + (1 - RIM_SHADE) * _smoothstep(np, 0, .06, e)))
    sand = sand[..., None]
    return grass * (1 - sand) + np.array(SAND) * bare * shade[..., None] * sand


assert all(math.isclose(sum(octave[1] for octave in group), 1) for group in (OCTAVES, BLEND_OCTAVES)), 'The octave weights must add up to 1'
