# SPDX-License-Identifier: MIT
"""The Training turf sample (2026-11-30): one-hue turf, a raised first cut and the rough kit's tufted rough.

Pure Python, so it can be tested without Unreal. ApplyTrainingTurf.py applies it to /Game/UOpenGolf/Maps/L_SavannaRange.

What the owner's reference screenshot (an OpenTeeGolf tee view) shows, and how the sample does it:
- Outside the putting green, cuts share one hue and differ mainly in lightness. Rough and fairway sit at about 83 degrees, the
  fairway about 1.2 times as light. The first cut lies between them, closer to the rough. TONES keeps one linear R/G
  and B/G ratio for those cuts. The putting surface uses the maintained green's softer olive tone.
- The rough is tufted, with gaps, and keeps visible blades far from the camera. It comes from the reusable rough kit
  (turf_roughs.py): Training places the PGA-height primary rough (ROUGH); the deep rough the owner saved on
  2026-11-30 is built too and can be placed instead (ApplyTrainingTurf.py --placement --rough deep).
- Each blade catches light: the rough's blades partly keep their own normals and have a sheen (BLADES). This breaks
  the earlier rule of straight-up blade normals for the Training families only; shimmer is measured.
- Mowing lines are crisp: each blade is mowed by where its root grows. The blade material samples the course field
  at the root and folds a blade that grows outside its cut flat onto its root (a fixed, non-moving vertex offset), so
  the lines follow the field's smooth outlines instead of the placement tiles' steps. The fold can only hide blades,
  so the rooted presets' edge tiles cross every outline (turf_roughs.TILED_EDGE). The rough rises out of the first
  cut over ROUGH_RISE_M.
- The far rough beyond its blades is shaded (FAR_ROUGH). Rough is never mown in lines (turf_roughs.MOW_LINES).

The techniques and starting numbers were studied from OpenTeeGolf's Unreal turf (GPL-3.0). No OpenTeeGolf code,
meshes or textures are used.
"""
import colorsys

import turf_palette as palette
import turf_roughs as roughs

# MPC_TurfMowing.TrainingTurf: (on, first-cut width in metres, rough rise in metres, rough height where it starts).
# The C++ range writes only MowingDirection, so this switch stays as saved in the collection.
GATE_PARAMETER = 'TrainingTurf'
FIRST_CUT_WIDTH_M = 1.5
ROUGH_RISE_M = .9
ROUGH_RISE_START = .35
# T_CourseSurfaceField stores fairway distance only to this many metres; the rough's rise must end inside it.
FIELD_FAIRWAY_RANGE_M = 2.5
GATE_ON = (1.0, FIRST_CUT_WIDTH_M, ROUGH_RISE_M, ROUGH_RISE_START)
GATE_OFF = (0.0, FIRST_CUT_WIDTH_M, ROUGH_RISE_M, ROUGH_RISE_START)
# Each blade's mowing line moves by up to this much, so the cut edge is not ruled.
EDGE_JITTER_M = .025

# Shared hue outside the putting surface. Fairway passes are mown light and dark.
# Calibrated against Training captures under the range's day light (see Docs/TurfWorkflow.md, Training sample): these
# are albedos, and the cuts render differently from them. The tall rough's tufts and the first cut's side-lit blades
# render lighter than their albedo, so the first cut is authored below the rough to render between the rough and the
# fairway, closer to the rough, and the fairway is authored about 1.6 times the rough to render about 1.25 times.
HUE = {'RG': .55, 'BG': .24}
GREEN = {'FairwayLight': .124, 'FairwayDark': .096, 'FirstCut': .060, 'Rough': .068, 'Collar': .100,
         'Green': palette.linear(palette.PALETTE['Green']['Mid'])[1], 'Tee': .140}
CUTS = tuple(GREEN)


def tone(name):
    """A cut's linear RGB."""
    if name == 'Green':
        return palette.linear(palette.PALETTE['Green']['Mid'])
    green = GREEN[name]
    return (HUE['RG'] * green, green, HUE['BG'] * green)


def _srgb(value):
    return 12.92 * value if value <= .0031308 else 1.055 * value ** (1 / 2.4) - .055


def hex_tone(name):
    return ''.join(f'{round(_srgb(v) * 255):02X}' for v in tone(name))


def hls(name):
    hue, lightness, saturation = colorsys.rgb_to_hls(*(_srgb(v) for v in tone(name)))
    return hue * 360, lightness, saturation


# The rough Training places (turf_roughs.ROUGHS). Both roughs' assets are built and kept configured.
ROUGH = 'Primary'
# Its rough band reaches this far from play.
ROUGH_BAND_M = 12.0
TONES = {name: tone(name) for name in CUTS}
TONES['Rough'] = tuple(v * roughs.ROUGHS[ROUGH].lightness for v in TONES['Rough'])

# The rough's ground and blades darken with distance, so rough beyond its blades reads as shaded grass.
FAR_ROUGH = {'RoughFarShadeStartCm': 4000.0, 'RoughFarShadeEndCm': 12000.0, 'RoughFarShade': .78}

# Blade zones for the mowing fold (BladeZone on each blade instance): 0 never folds.
ZONES = {'None': 0, 'Fairway': 1, 'FirstCut': 2, 'Rough': roughs.ROUGH_ZONE}

# Blade instance settings per Training family. Defaults on M_CutTurfBlades reproduce the maintained blades:
# BladeNormalUp 1, Specular .08, Roughness .94, no hue variation, no dry blades, zone 0, no mowing switch.
# The rough kit's families keep their own look (turf_roughs.BLADES).
BLADES = {
    **roughs.BLADES,
    'FirstCutTraining': {'BladeNormalUp': .85, 'Specular': .1, 'Roughness': .82, 'BladeHueVariation': .5,
                         'BladeDryShare': 0, 'BladeThatchTint': (.62, .62, .62, 1), 'BladeTipTint': (1.03, 1.03, .97, 1),
                         'BladeTipAmount': .25, 'BladeBaseEnd': .6, 'BladeTipStart': .6, 'FadeStartCm': 900,
                         'FadeEndCm': 1400, 'FadeJitterCm': 150, 'BladeZone': ZONES['FirstCut']},
}
# Instances that run the mowing fold (a static switch, so the maintained blades compile without any vertex offset).
MOWED = tuple(BLADES)
# Training's fairway, tee box and collar blades are the maintained meshes, which store no blade roots. These Training
# instances of them (Training family: maintained family) fold each vertex past its kind's edge (BladeRooted 0), so the
# blades stop on the boundary line while their tiles overlap it and cover the ground right up to it. The shared
# instances and presets other courses use stay as they are.
EDGE_FOLDED = {'FairwayTraining': 'Fairway', 'CollarTraining': 'Collar'}
EDGE_FOLDED_BLADES = {family: {'BladeRooted': 0.0, 'BladeZone': ZONES['Fairway']} for family in EDGE_FOLDED}
EDGE_INSTANCES = {family: f'MI_Turf{family}Blades' for family in EDGE_FOLDED}
INSTANCES = {**{family: f'MI_Turf{family}Blades' for family in BLADES}, **EDGE_INSTANCES}

# Training's ground is cut along its spline boundaries (TrainingSplines.py): each preset grows on its boundary kind's
# faces (UOpenGolfVegetationPreset::BoundaryKind), and its blades are folded along that kind's own edge lines. The first
# cut's distance band reaches this far, so a first cut widened by hand still gets its blades.
FIRST_CUT_REACH_M = FIRST_CUT_WIDTH_M + 2.0
BOUNDARY_KINDS = {'DA_TurfFairwayTrainingGrass': 'fairway', 'DA_TurfTeeBoxTrainingGrass': 'teebox',
                  'DA_TurfCollarTrainingGrass': 'collar', 'DA_TurfFirstCutTrainingGrass': 'first_cut',
                  **{name: 'rough' for key in roughs.ROUGHS for name in roughs.preset_names(key)}}

# Vegetation presets for the sample, by asset name. The rooted tiled presets overlap each mowing line: the first cut's
# distance band reaches past its outer line, and their edge tiles cross every region outline by
# turf_roughs.EDGE_OVERLAP_M. The blade material cuts each line where the field puts it (turf_roughs.ROOTED explains
# the wind-motion settings). The fairway, tee box and collar blades fold the same way through their EDGE_FOLDED
# instances (blade_material), which need the same wind motion: the fold is a vertex offset.
_ROOTED = {**roughs.ROOTED, **roughs.TILED_EDGE}
_FAIRWAY = {**_ROOTED, 'family': 'Fairway', 'surface': 'FAIRWAY', 'cull_distance_m': 10, 'boundary_clearance_m': 0.0,
            'tile_sink_m': .0005, 'maximum_tile_tilt_deg': 3, 'blade_material': INSTANCES['FairwayTraining']}
PRESETS = {
    'DA_TurfFairwayTrainingGrass': _FAIRWAY,
    'DA_TurfTeeBoxTrainingGrass': {**_FAIRWAY, 'seed': 1741},
    'DA_TurfCollarTrainingGrass': {
        **_FAIRWAY, 'family': 'Collar', 'surface': 'FRINGE', 'seed': 1751, 'blade_material': INSTANCES['CollarTraining']},
    'DA_TurfFirstCutTrainingGrass': {
        **_ROOTED, 'family': 'FirstCutTraining', 'surface': 'ROUGH', 'cull_distance_m': 16,
        'boundary_clearance_m': 0.0, 'use_distance_surface': True, 'distance_surface': 'FAIRWAY',
        'maximum_distance_from_play_m': FIRST_CUT_REACH_M, 'tile_sink_m': .002, 'maximum_tile_tilt_deg': 3},
    # Both roughs, so either can be placed (sample_presets).
    **{name: settings for key in roughs.ROUGHS
       for name, settings in roughs.presets(key, FIRST_CUT_WIDTH_M, ROUGH_BAND_M).items()},
}
for _name, _kind in BOUNDARY_KINDS.items():
    if _name in PRESETS:
        PRESETS[_name] = {**PRESETS[_name], 'boundary_kind': _kind}
PRESETS_PATH = '/OpenGolfSavanna/CutTurf/Presets/'


def sample_presets(rough=ROUGH):
    """The course grass presets on the Training terrain with the sample on, placing the given rough."""
    return ('DA_TurfFairwayTrainingGrass', 'DA_TurfTeeBoxTrainingGrass', 'DA_TurfCollarTrainingGrass',
            'DA_TurfFirstCutTrainingGrass', *roughs.preset_names(rough))


def rough_preset(rough=ROUGH):
    """The placed rough's blade preset, which FixTurfTransitions keeps on the Training terrain."""
    return PRESETS_PATH + roughs.preset_names(rough)[0]


SAMPLE_PRESETS = sample_presets()
# Shared presets an earlier sample gave a boundary kind; they lose it, so other courses place them as before.
UNBOUND_SHARED_PRESETS = ('DA_TurfCollarGrass',)

# Light that matches the reference screenshot's late sun, for judging the sample (AOpenGolfEnvironment Daylight:
# 0.5 is the range's day light, 1 is sunset). The grade is an unbound post-process volume, on only when asked.
REFERENCE_DAYLIGHT = .8
DAY_DAYLIGHT = .5
GRADE = {'color_saturation': 1.1, 'color_contrast': 1.1, 'white_temp': 6900.0}
# Screen-space contact shadows from the Training sun, also cast by the grass, which casts no shadow maps: they draw the
# shade at the foot of the first cut and the rough, which is what makes the cuts read as raised in a low sun.
CONTACT_SHADOWS = {'contact_shadow_length': .04, 'contact_shadow_length_in_ws': False,
                   'contact_shadow_casting_intensity': 1.0, 'contact_shadow_non_casting_intensity': 1.0}
NO_CONTACT_SHADOWS = {'contact_shadow_length': 0.0, 'contact_shadow_length_in_ws': False,
                      'contact_shadow_casting_intensity': 1.0, 'contact_shadow_non_casting_intensity': 0.0}
GRADE_LABEL = 'PostProcess_TrainingTurfGrade'


def check():
    """Fail fast if the sample's numbers cannot work together."""
    if FIRST_CUT_WIDTH_M + ROUGH_RISE_M > FIELD_FAIRWAY_RANGE_M - .05:
        raise ValueError('The rough must reach full height inside the course field\'s fairway range')
    if not 0 < ROUGH_RISE_START < 1:
        raise ValueError('The rough starts its rise at a share of its height')
    if set(BLADES) | set(EDGE_FOLDED.values()) != {p['family'] for p in PRESETS.values() if p.get('wind_motion')}:
        raise ValueError('Every mowed family needs a preset that runs its vertex offset')
    for name, preset in PRESETS.items():
        material = preset.get('blade_material')
        if material and (material not in (INSTANCES[f] for f in EDGE_FOLDED)
                         or EDGE_FOLDED[material[len('MI_Turf'):-len('Blades')]] != preset['family']):
            raise ValueError(f'{name}: its blade material must be its family\'s edge-folded Training instance')
        if material and (not preset.get('wind_motion') or not preset.get('edge_overlap_m')):
            raise ValueError(f'{name}: an edge-folded preset needs wind motion and an edge overlap')
    return True
