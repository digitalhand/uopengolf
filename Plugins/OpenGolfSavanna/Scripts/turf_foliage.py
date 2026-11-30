# SPDX-License-Identifier: MIT
"""Foliage Mode settings for the round turf clumps (blender/turf_rules.CIRCLES). Pure Python, so it can be tested
without Unreal; ApplyTurfCircles.py writes them into FoliageType assets.

Each patch size of a family is four foliage types, one per mesh variant. Select the four of one size together in the
Foliage palette and paint. Foliage Mode places up to each type's density, so the densities alone set how full a painted
area gets: together the four place COVERAGE times the painted area in full-density patch area, which closes the gaps
between feathered edges. Radius keeps one variant's patches from stacking on each other.

The foliage types live in /OpenGolfSavanna/CutTurf/FoliageTypes, which the base game always cooks
(Config/DefaultGame.ini), so every course can paint with them.
"""
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent / 'blender'))
from turf_rules import CIRCLES, circle_mesh_name  # noqa: E402

MESHES = '/OpenGolfSavanna/CutTurf/Meshes'
FOLDER = 'CutTurf/FoliageTypes'
# Short blades read as texture beyond a few metres: they are drawn near the camera only, over ground of the same
# colour. Instances cull from CULL_START of this distance. The 50 mm rough reads farther. Shared by the scripted
# course grass (BuildCutTurf.py) and the painted clumps, so both draw alike.
CULL_DISTANCE_M = {'Fairway': 10, 'Collar': 10, 'Rough': 24}
CULL_START = .75
COVERAGE = 2.0
# Share of a patch's nominal disc its blades fill at tile density: the lobed, feathered outline (turf_rules) leaves the
# rest thinner or empty. test_turf_foliage checks it against the generator.
PATCH_AREA_SHARE = .6
VARIANTS = 4
# Foliage density counts instances per 1000 x 1000 Unreal units, 10 m by 10 m.
DENSITY_AREA_M2 = 100.0
RADIUS_SHARE = .3
SCALE = (.9, 1.1)
MAXIMUM_SLOPE_DEG = 35


def foliage_type_name(family, label, number):
    """FT_TurfFairway_Circle40cm_01 for the mesh SM_TurfFairway_Circle40cm_01."""
    return 'FT_' + circle_mesh_name(family, label, number)[len('SM_'):]


def foliage_types():
    """Every round clump's foliage type: its name, folder and mesh, and the settings Foliage Mode paints with."""
    result = []
    for family, sizes in CIRCLES.items():
        distance = CULL_DISTANCE_M[family] * 100
        cull = (round(distance * CULL_START), round(distance))
        for diameter, label in sizes:
            density = COVERAGE * DENSITY_AREA_M2 / (math.pi * (diameter / 2) ** 2 * PATCH_AREA_SHARE) / VARIANTS
            for number in range(1, VARIANTS + 1):
                result.append({
                    'name': foliage_type_name(family, label, number), 'folder': f'{FOLDER}/{family}',
                    'mesh': f'{MESHES}/{family}/{circle_mesh_name(family, label, number)}',
                    'family': family, 'diameter_m': diameter, 'density': round(density, 3),
                    'radius_cm': round(diameter * 100 * RADIUS_SHARE, 1), 'scale': SCALE, 'z_offset_cm': (0.0, 0.0),
                    'ground_slope_deg': (0.0, MAXIMUM_SLOPE_DEG), 'cull_distance_cm': cull})
    return result
