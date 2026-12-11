# SPDX-License-Identifier: MIT
"""Turf and rough-grass colours, and the colour HLSL that mixes them. Pure Python, so it can be tested without Unreal.

Real maintained turf is not one green: it drifts between drier, yellower patches and lusher, bluer
ones over a few metres. Each turf family has a mid tone and two patch tones (sRGB hex).

Calibration (2026-11-20): the owner's reference screenshots render, as sRGB means:
- dark olive rough `323C12` (73 degrees hue, 0.155 lightness, 0.53 saturation), with near-black gaps between blades;
- first cut `708036` and fairway `6D7E3C`, about equally light (0.36);
- green about `77883F` (0.39), a little lighter than the fairway.
Each family's tones moved by the hue, saturation and lightness difference between that and the range's Play captures
(AfterRough-20261121-065541, ColorMatch1b-20261121-071548, then a viewport capture of the green and View0's tee), so their dry and lush patches keep their relationships. Collar takes the mean of the
fairway and green changes, the tee the green's. Earlier owner samples (2026-10-27) set darker, more mottled tones.
On 2026-11-23 the collar took the first cut's tones and patch settings, and the first cut stopped being drawn.
On 2026-11-26 the owner found the fairway too bright a green and gave it the rough's tones, patch settings and blade
gradient (ROUGH_STYLE); the fairway keeps its own 15 mm blades, texture grain and mowing stripes. The green is unchanged.
After the first sample the owner asked for the fairway 20% lighter than the rough and approved FAIRWAY_LIGHTNESS.
The Blender colours in blender/turf_rules.py are only the bake base: the turf field rescales each
texture to these tones.
"""
import colorsys

# The 50 mm rough: dark olive, far darker than the first cut, like the reference screenshots.
ROUGH_TONES = {'Mid': '435126', 'Dry': '535C2C', 'Lush': '374622'}
# The fairway is the rough's tones made this much lighter (2026-11-26). Scaling these dark sRGB tones keeps their hue and
# saturation and multiplies their lightness. The owner asked for the fairway 20% lighter than the rough and approved
# authored x1.2 as seen on the training map ("the color is perfect"). It renders about 1.34x the rough's lightness
# beside it in RangeTerrain View 6 and View 9; x1.07, calibrated to render 1.2x, was 13% darker than the approved look.
FAIRWAY_LIGHTNESS = 1.2

# The Training turf sample's one-hue tones live in training_turf.py; it replaces these tones on the Training map while
# its MPC_TurfMowing.TrainingTurf switch is on.

def _scaled(hex_rgb, factor):
    return ''.join(f'{min(255, round(int(hex_rgb[i:i + 2], 16) * factor)):02X}' for i in (0, 2, 4))


PALETTE = {
    # The approved dark olive fairway uses the rough's tones at the authored lightness above.
    'Fairway': {tone: _scaled(color, FAIRWAY_LIGHTNESS) for tone, color in ROUGH_TONES.items()},
    # The fairway's first cut is no longer drawn (2026-11-23): the fairway meets the rough directly. Its tones stay as
    # the green fringe's colour and as a rollback.
    'FirstCut': {'Mid': '5F6F37', 'Dry': '717837', 'Lush': '4D612E'},
    # The fringe around the green: the owner asked for the former first cut's colour (2026-11-23); the earlier collar
    # tones (Mid 63763F) rendered too light beside the green.
    'Collar': {'Mid': '5F6F37', 'Dry': '717837', 'Lush': '4D612E'},
    'Green': {'Mid': '607140', 'Dry': '69753F', 'Lush': '556A39'},
    'Tee': {'Mid': '667843', 'Dry': '707C42', 'Lush': '576E3A'},
    'Rough': dict(ROUGH_TONES),
}
# How far each family moves towards its patch tones (0 = mid tone only) and its brightness variation.
# Full patch tones read as blotches in Play (calibration round 1); about half matches the samples.
HUE_AMOUNT = {'Fairway': .30, 'FirstCut': .25, 'Collar': .25, 'Green': .12, 'Tee': .15, 'Rough': .30}
MACRO_STRENGTH = {'Fairway': .20, 'FirstCut': .20, 'Collar': .20, 'Green': .035, 'Tee': .05, 'Rough': .20}
# Smaller patches carry the texture between individual blades and broad colour changes.
HUE_CELLS_CM = (700, 90, 25)
BRIGHT_CELL_CM = 65
# Rough blades darken towards a near-black thatch at the root and turn a lighter olive at the tip, like the
# reference's dark gaps between blades. BladeHeight red runs from 0 at the root to 1 at the tallest point of the
# tile. Hex values are sRGB.
ROUGH_BLADE = {'Thatch': '1F2609', 'Tip': '5A6630', 'BaseEnd': .45, 'TipStart': .6, 'TipAmount': .5}
# Families drawn in the rough's style: its tones, blade gradient and baked dark gaps, each at its own blade height.
ROUGH_STYLE = ('Rough', 'Fairway')
# Tall rough (MI_GrassMedium01, Poly Haven Grass Medium). No longer placed on the range (2026-11-20); kept for the
# savanna generator and as a rollback. Its pale blades read near white under the range's
# sun, so they are darkened; the earlier saturation boost (1.6) and pure-green tint read as a dark,
# blue-free green. An olive tint and a little dryness give the samples' rough; more dryness reads as dead grass. Hex values are sRGB.
GRASS_CELLS_CM = (300, 900)
ROUGH_GRASS = {'Brightness': .7, 'Saturation': 1.0, 'Tint': 'B2CB90', 'DryNearPlay': .1, 'DryJitter': .35}

# Fine patch weights dominate; the broad field stays subtle.
HUE_HLSL = 'return 0.2*A+0.4*B+0.4*Cn;'
BRIGHT_HLSL = 'return 0.2*Macro+0.8*D;'
# The mid tone moves towards Dry or Lush, the texture keeps its own grain around that tone, and stripes
# fade out as their screen footprint grows, so far stripes cannot alias.
FAMILY_PATCH_HLSL = '''float h=(smoothstep(0.15,0.85,Hue)-0.5)*2*HueAmount;
float3 base=h<0?lerp(T,Lush,-h):lerp(T,Dry,h);
float3 tex=C*base/max(M,0.001);'''
FAMILY_TONE_HLSL = FAMILY_PATCH_HLSL + '''
float stripe=0.5+0.5*sin(P.y/max(Period,1.0)*3.14159265);
float band=Contrast*(stripe-0.5)*(1-smoothstep(40.0,200.0,fwidth(P.y)*400.0/max(Period,1.0)));'''
FAMILY_COLOR_RETURN_HLSL = 'return lerp(base,tex,Detail)*(1+(Bright-0.5)*Strength+band);'
FAMILY_COLOR_HLSL = FAMILY_TONE_HLSL + FAMILY_COLOR_RETURN_HLSL
# Two octaves stretched back towards the full 0..1 range.
GRASS_PATCH_HLSL = 'return saturate(0.5+(0.6*A+0.4*B-0.5)*1.8);'
# Dryness varies with world position, never per instance: a tiled square of tufts is one instance.
GRASS_COLOR_HLSL = ('float dryness=saturate(lerp(Far,Near,M)+(Noise-0.5)*Jit);'
                    'float3 c=lerp(A,D*DT,dryness)*T*lerp(1,O,S)*B;'
                    'return lerp(dot(c,float3(0.2126,0.7152,0.0722)).xxx,c,Sat);')

# Mixed-tone greens (2026-12-10). The owner found the putting green one flat colour. The owner's reference screenshots
# show real greens with tones mixed in at two scales: soft yellower-lighter and bluer-darker patches a few metres across,
# and small yellow-green and dark green flecks. Their close-up averages #788A47, the green's calibrated target, so the
# mottle keeps the green's mean colour and only adds variation. It multiplies the green's colour by:
# - patches: two value-noise octaves (GREEN_PATCH_CELLS_CM), tinted towards Yellow (and lighter) or Blue (and darker);
# - speckle: two finer octaves (GREEN_SPECKLE_CELLS_CM), shaped into sparse flecks, yellow-lighter or blue-darker.
# The tints are normalised to unit luma, so hue and brightness are set apart, and both layers are symmetric around 1, so
# the mean colour stays. Each octave fades to its neutral 0.5 as its cell shrinks under a pixel (turf_field.faded_noise),
# so the flecks are gone before they could shimmer. Amounts of 0 give exactly the old green; they are the material's
# defaults, and the values below are set per instance (turf_shading.configure), so a course can be held back
# (course_turf.GREEN_MOTTLE_HELD). The tee is not touched: only the Green family draws the mottle.
GREEN_PATCH_CELLS_CM = (420, 160)
GREEN_SPECKLE_CELLS_CM = (6, 2.5)
GREEN_MOTTLE_SEEDS = (21, 22, 23, 24)
GREEN_PATCH_WEIGHTS = (.6, .4)
GREEN_PATCH_STRETCH = 1.8
GREEN_SPECKLE_WEIGHTS = (.55, .45)
# Fleck shape on |speckle|, which runs 0..1: about a fifth of the surface is flecked, half yellow and half dark.
GREEN_SPECKLE_EDGES = (.25, .55)
# Starting values for the owner's review on Training. Tints are linear multipliers.
GREEN_MOTTLE = {'PatchHue': .5, 'PatchBright': .10, 'Speckle': .35, 'SpeckleContrast': .18,
                'Yellow': (1.10, 1.03, .82), 'Blue': (.91, 1.0, 1.18)}
GREEN_MOTTLE_AMOUNTS = ('PatchHue', 'PatchBright', 'Speckle', 'SpeckleContrast')
GREEN_MOTTLE_TINTS = ('Yellow', 'Blue')
GREEN_MOTTLE_PREFIX = 'GreenMottle'


def green_mottle_parameter(key):
    """The material parameter name of a GREEN_MOTTLE setting."""
    if key not in GREEN_MOTTLE:
        raise KeyError(key)
    return GREEN_MOTTLE_PREFIX + key


def _f(value):
    return f'{float(value):.6f}'


# Pins: Pa, Pb (patch octaves), Sa, Sb (speckle octaves), the four amounts and the two tints. Runs after
# FAMILY_PATCH_HLSL, which sets base and tex.
GREEN_MOTTLE_HLSL = (
    '\nfloat3 W=float3(0.2126,0.7152,0.0722);\n'
    'float3 Yn=Yellow/max(dot(Yellow,W),0.001), Bn=Blue/max(dot(Blue,W),0.001);\n'
    f'float ph=(saturate(0.5+({_f(GREEN_PATCH_WEIGHTS[0])}*Pa+{_f(GREEN_PATCH_WEIGHTS[1])}*Pb-0.5)'
    f'*{_f(GREEN_PATCH_STRETCH)})-0.5)*2;\n'
    'float3 mottle=lerp(1.0,ph>0?Yn:Bn,abs(ph)*PatchHue)*(1+ph*PatchBright);\n'
    f'float sp=({_f(GREEN_SPECKLE_WEIGHTS[0])}*Sa+{_f(GREEN_SPECKLE_WEIGHTS[1])}*Sb-0.5)*2;\n'
    f'float fleck=smoothstep({_f(GREEN_SPECKLE_EDGES[0])},{_f(GREEN_SPECKLE_EDGES[1])},abs(sp))*Speckle;\n'
    'mottle*=lerp(1.0,sp>0?Yn*(1+SpeckleContrast):Bn*(1-SpeckleContrast),fleck);\n'
    'base*=mottle; tex*=mottle;\n')


def green_mottle(pa, pb, sa, sb, settings=None):
    """NumPy reference of GREEN_MOTTLE_HLSL: the linear RGB multiplier for octave values in 0..1 (arrays of one
    shape); the result has a trailing axis of 3."""
    import numpy as np
    s = {**GREEN_MOTTLE, **(settings or {})}
    w = np.array([.2126, .7152, .0722])
    yn = np.asarray(s['Yellow'], float) / max(float(np.dot(s['Yellow'], w)), .001)
    bn = np.asarray(s['Blue'], float) / max(float(np.dot(s['Blue'], w)), .001)
    pa, pb, sa, sb = (np.asarray(v, float)[..., None] for v in (pa, pb, sa, sb))
    ph = (np.clip(.5 + (GREEN_PATCH_WEIGHTS[0] * pa + GREEN_PATCH_WEIGHTS[1] * pb - .5) * GREEN_PATCH_STRETCH, 0, 1)
          - .5) * 2
    mottle = (1 + (np.where(ph > 0, yn, bn) - 1) * np.abs(ph) * s['PatchHue']) * (1 + ph * s['PatchBright'])
    sp = (GREEN_SPECKLE_WEIGHTS[0] * sa + GREEN_SPECKLE_WEIGHTS[1] * sb - .5) * 2
    lo, hi = GREEN_SPECKLE_EDGES
    t = np.clip((np.abs(sp) - lo) / (hi - lo), 0, 1)
    fleck = t * t * (3 - 2 * t) * s['Speckle']
    tint = np.where(sp > 0, yn * (1 + s['SpeckleContrast']), bn * (1 - s['SpeckleContrast']))
    return mottle * (1 + (tint - 1) * fleck)


def _rgb(hex_rgb):
    return tuple(int(hex_rgb[i:i + 2], 16) / 255 for i in (0, 2, 4))


def hls(hex_rgb):
    """Hue in degrees, lightness and saturation of an sRGB hex colour."""
    hue, lightness, saturation = colorsys.rgb_to_hls(*_rgb(hex_rgb))
    return hue * 360, lightness, saturation


def linear(hex_rgb):
    """Linear RGB of an sRGB hex colour, as material vector parameters store it."""
    return tuple(v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4 for v in _rgb(hex_rgb))


def _luma(rgb):
    return .2126 * rgb[0] + .7152 * rgb[1] + .0722 * rgb[2]


def blade_tints(family):
    """Linear multipliers of a rough-style family's colour: (thatch, tip), taken relative to the rough's mid tone, so a
    lighter family keeps the same root-to-tip style at its own tone. The tip tint keeps the mid tone's brightness and
    changes only its hue, so blades seen from above still match the ground under them."""
    if family not in ROUGH_STYLE:
        raise ValueError(f'{family} is not drawn in the rough style; choose from {ROUGH_STYLE}')
    mid = linear(PALETTE['Rough']['Mid'])
    thatch = tuple(t / m for t, m in zip(linear(ROUGH_BLADE['Thatch']), mid))
    tip = tuple(t / m for t, m in zip(linear(ROUGH_BLADE['Tip']), mid))
    scale = _luma(mid) / _luma([t * m for t, m in zip(tip, mid)])
    return thatch, tuple(v * scale for v in tip)


# The savanna ground (M_SavannaGround's RoughLow/RoughHigh, linear) shows only where the rough fades into the
# desert, so its rough colours follow the rough palette.
ROUGH_UNDERLAY = {'RoughLow': linear(PALETTE['Rough']['Lush']), 'RoughHigh': linear(PALETTE['Rough']['Dry'])}
