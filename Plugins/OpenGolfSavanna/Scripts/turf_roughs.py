# SPDX-License-Identifier: MIT
"""The rough kit (2026-11-30): two reusable roughs for any course, a PGA-height primary rough and a deep rough.

Pure Python, so it can be tested without Unreal. Both roughs are tufted blades with each blade's root stored in its
mesh, so the blade material mows a blade by where it grows (the static mowing fold), and both have scattered tufts
that draw out to 150 m. Their meshes come from blender/turf_rules.py ROUGHS and ROUGH_TUFTS, exported with
ExportCutTurf.py --rooted into /OpenGolfSavanna/CutTurf/Meshes/<family>.

- Primary: PGA Tour primary rough, blades 66-100 mm (2.6-3.9 in, median about 82 mm) with tufts at mowing height.
- Deep: the Training sample's rough the owner saved on 2026-11-30, blades 82-150 mm (3.2-5.9 in) with 11-22 cm tufts.

Rough is never mown in lines (MOW_LINES). Mow lines on rough are unusual and unrealistic, on any course; only the
fairway is mown in passes.

Using a rough on a course:
- presets(rough, first_cut_width_m, band_m) gives the vegetation preset settings for that course's band;
- the blade instances (INSTANCES, MI_Turf<family>Blades) read one course's field (CourseField, FieldBoundsM, origin,
  forward, TeeBox). Another course needs its own child instances bound to its own field;
- the fold and the one-hue tones act only while MPC_TurfMowing.TrainingTurf is on (see training_turf.py).
"""
from dataclasses import dataclass

# Rough is never mown in lines: no stripe passes, contrast or mowing pattern on rough blades or rough ground.
MOW_LINES = False

# BladeZone of every rough family: the mowing fold keeps rough blades only where the course field puts rough.
ROUGH_ZONE = 3


@dataclass(frozen=True)
class Rough:
    blade: str
    tuft: str
    # Measured blade tip heights in millimetres (test_turf_rules), for docs and reports.
    blade_mm: tuple[int, int]
    tuft_mm: tuple[int, int]
    # Uniform placement scale of the tufts.
    tuft_scale: tuple[float, float]
    # Multiplies the shared rough tone (training_turf.GREEN['Rough']) while this rough is placed, so each rough can
    # render at the same lightness. The deep rough is the calibrated reference.
    lightness: float = 1.0


ROUGHS = {
    'Primary': Rough('RoughPrimary', 'RoughPrimaryTuft', (66, 100), (74, 103), (1.0, 1.1), lightness=.93),
    'Deep': Rough('RoughDeep', 'RoughDeepTuft', (80, 150), (117, 215), (1.1, 1.45)),
}
FAMILIES = tuple(family for rough in ROUGHS.values() for family in (rough.blade, rough.tuft))

# Blade look shared by both roughs. Defaults on M_CutTurfBlades reproduce the maintained blades: BladeNormalUp 1,
# Specular .08, Roughness .94, no hue variation, no dry blades, zone 0, no mowing fold. Rough blades partly keep their
# own normals and have a sheen, so they catch the light one by one; the self-shade lightens towards the root instead of
# a near-black thatch.
LOOK = {'BladeNormalUp': .72, 'Specular': .12, 'Roughness': .78, 'BladeHueVariation': .5, 'BladeDryShare': .03,
        'BladeThatchTint': (.55, .55, .55, 1), 'BladeTipTint': (1.06, 1.04, .94, 1), 'BladeTipAmount': .35,
        'BladeBaseEnd': .7, 'BladeTipStart': .55, 'BladeZone': ROUGH_ZONE}
# Per-blade tone fades to the field colour before the instances cull (blades at 60 m, tufts at 150 m).
BLADE_FADE = {'FadeStartCm': 4200, 'FadeEndCm': 5800, 'FadeJitterCm': 400}
TUFT_FADE = {'FadeStartCm': 11000, 'FadeEndCm': 14500, 'FadeJitterCm': 400}
BLADES = {family: {**LOOK, **(TUFT_FADE if family.endswith('Tuft') else BLADE_FADE)} for family in FAMILIES}
INSTANCES = {family: f'MI_Turf{family}Blades' for family in FAMILIES}

BLADE_CULL_M = 60
TUFT_CULL_M = 150
TUFT_SEPARATION_M = .8
# Tufts start this far past the first cut, so none stands in the rough's rise out of it.
TUFT_START_M = .6
# Placement that lets the instances run the mowing fold. bWindMotion only enables the vertex offset (there is no wind
# motion in these materials); it must never stop with distance, or folded blades would stand again far away. The
# fold, not a per-tile taper, cuts each mowing line.
ROOTED = {'wind_motion': True, 'wind_motion_disable_distance_m': 0.0, 'rough_edge_taper_m': 0.0,
          'visual_fairway_collar_width_m': 0.0}
# Tiled rooted blades keep their edge tiles across every outline by this much (UOpenGolfVegetationPreset::
# EdgeOverlapM), so the fold draws each line along the field instead of the tiles' 12.5 cm staircase (2026-12-01). It
# covers the fold's per-blade jitter, half the ground's edge wobble and half an 8-bit field step, which can move the line
# outward (test_training_turf checks the sum).
EDGE_OVERLAP_M = .05
# The surfaces edge tiles may cross onto: the ones the blade material folds a rooted blade on (fairway, fringe and sand
# field channels). The fold never tests the green, so a green with no fringe ring would keep the blades standing.
FOLDED_SURFACES = ('FAIRWAY', 'FRINGE', 'SAND')
TILED_EDGE = {'edge_overlap_m': EDGE_OVERLAP_M, 'edge_overlap_surfaces': FOLDED_SURFACES}


def preset_names(rough):
    """(blade preset, tuft preset) asset names of a rough, such as DA_TurfRoughPrimaryGrass."""
    kit = ROUGHS[rough]
    return f'DA_Turf{kit.blade}Grass', f'DA_Turf{kit.tuft}Grass'


def presets(rough, first_cut_width_m, band_m):
    """Vegetation preset settings of one rough on a course: blades tiled over the rough out to band_m metres from
    play, tufts scattered from just past the first cut. Tiled blades cover the first cut's outer line and overlap
    every region outline (TILED_EDGE); the fold cuts each line where the course field puts it."""
    kit = ROUGHS[rough]
    if band_m <= first_cut_width_m + TUFT_START_M:
        raise ValueError(f'The rough band ({band_m} m) must reach past the first cut ({first_cut_width_m} m)')
    blade_name, tuft_name = preset_names(rough)
    return {
        blade_name: {**ROOTED, **TILED_EDGE, 'family': kit.blade, 'surface': 'ROUGH', 'cull_distance_m': BLADE_CULL_M,
                     'boundary_clearance_m': 0.0, 'maximum_distance_from_play_m': band_m, 'tile_sink_m': .003,
                     'maximum_tile_tilt_deg': 2},
        tuft_name: {**ROOTED, 'family': kit.tuft, 'surface': 'ROUGH', 'cull_distance_m': TUFT_CULL_M,
                    'placement_pattern': 'RANDOM_SEPARATED', 'minimum_separation_m': TUFT_SEPARATION_M,
                    'scale_range': kit.tuft_scale, 'boundary_clearance_m': .5,
                    'minimum_distance_from_play_m': first_cut_width_m + TUFT_START_M,
                    'maximum_distance_from_play_m': band_m},
    }
